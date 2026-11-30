/*
 * Akku-Ueberwachung und Matter Power Source Cluster (Battery + Rechargeable).
 *
 * VBAT_SENSE = Vbat/2 (1M/1M), VBUS_SENSE = Vbus/2 (100k/100k).
 * Ein esp_timer weckt alle CONFIG_LK_BATTERY_INTERVAL_S Sekunden; Messung und
 * Attribut-Updates laufen ueber ScheduleWork im Matter-Thread (Stack-Lock gehalten).
 *
 * Schwacher Akku (< LK_VBAT_WARN_MV): Helligkeit auf LK_LOWBAT_MAX_PCT begrenzt.
 * Leerer Akku (< LK_VBAT_CUTOFF_MV): Kette blendet ueber LK_LOWBAT_OFF_FADE_MS aus.
 *
 * Hinweis: Bei leuchtender Kette sackt Vbat unter Last ab. Die Prozentanzeige ist
 * deshalb im Aus-Zustand genauer; fuer die Abschaltschwelle ist der Lastwert richtig.
 */
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <inttypes.h>
#include <string.h>

#include <esp_matter.h>
#include <platform/PlatformManager.h>
#include <app_priv.h>

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "battery";

static adc_oneshot_unit_handle_t s_adc = nullptr;
static adc_channel_t s_ch_vbat, s_ch_vbus;
static adc_cali_handle_t s_cali_vbat = nullptr, s_cali_vbus = nullptr;
static uint16_t s_endpoint = 0;
static esp_timer_handle_t s_timer = nullptr;

/* Power Source enums (Matter-Spezifikation) */
enum : uint8_t { kStatusActive = 1 };
enum : uint8_t { kChargeOk = 0, kChargeWarning = 1, kChargeCritical = 2 };
enum : uint8_t { kReplaceUserReplaceable = 2 };
enum : uint8_t { kStateUnknown = 0, kStateCharging = 1, kStateFull = 2, kStateNotCharging = 3 };

esp_err_t battery_add_cluster(endpoint_t *endpoint)
{
    cluster::power_source::config_t cfg;
    cfg.status = kStatusActive;
    cfg.order = 0;
    strncpy(cfg.description, "Li-Ion 1S", sizeof(cfg.description) - 1);
    cfg.feature_flags = cluster::power_source::feature::battery::get_id() |
                        cluster::power_source::feature::rechargeable::get_id();
    cfg.features.battery.bat_charge_level = kChargeOk;
    cfg.features.battery.bat_replacement_needed = false;
    cfg.features.battery.bat_replaceability = kReplaceUserReplaceable;
    cfg.features.rechargeable.bat_charge_state = kStateUnknown;
    cfg.features.rechargeable.bat_functional_while_charging = true;

    cluster_t *c = cluster::power_source::create(endpoint, &cfg, CLUSTER_FLAG_SERVER);
    if (!c) {
        ESP_LOGE(TAG, "Power Source Cluster konnte nicht angelegt werden");
        return ESP_FAIL;
    }
    /* Optionale Attribute, die Apple Home / Home Assistant anzeigen */
    /* Legacy-Datenmodell von esp-matter: create_*(cluster, wert, min, max) */
    cluster::power_source::attribute::create_bat_voltage(c, nullable<uint32_t>(), nullable<uint32_t>(0),
                                                         nullable<uint32_t>(5000));
    /* BatPercentRemaining in halben Prozent: 0..200 */
    cluster::power_source::attribute::create_bat_percent_remaining(c, nullable<uint8_t>(), nullable<uint8_t>(0),
                                                                   nullable<uint8_t>(200));
    cluster::power_source::attribute::create_bat_present(c, true);
    cluster::power_source::attribute::create_bat_capacity(c, CONFIG_LK_BATTERY_CAPACITY_MAH, 0, 100000);
    return ESP_OK;
}

static adc_cali_handle_t make_cali(adc_channel_t ch)
{
    adc_cali_handle_t h = nullptr;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cc = {};
    cc.unit_id = ADC_UNIT_1;
    cc.chan = ch;
    cc.atten = ADC_ATTEN_DB_12;
    cc.bitwidth = ADC_BITWIDTH_DEFAULT;
    if (adc_cali_create_scheme_curve_fitting(&cc, &h) != ESP_OK) {
        h = nullptr;
    }
#endif
    if (!h) {
        ESP_LOGW(TAG, "Keine ADC-Kalibrierung fuer Kanal %d", ch);
    }
    return h;
}

static int read_mv(adc_channel_t ch, adc_cali_handle_t cali)
{
    int acc = 0;
    const int n = 8;
    for (int i = 0; i < n; i++) {
        int raw = 0, mv = 0;
        adc_oneshot_read(s_adc, ch, &raw);
        if (cali && adc_cali_raw_to_voltage(cali, raw, &mv) == ESP_OK) {
            acc += mv;
        } else {
            acc += raw * 3300 / 4095; /* grobe Naeherung ohne Kalibrierung */
        }
    }
    return acc / n;
}

/* Ruhespannungskurve Li-Ion (grob). Rueckgabe in Prozent 0..100 */
static uint8_t mv_to_percent(int mv)
{
    static const struct { int mv; int pct; } t[] = {
        {4200, 100}, {4100, 90}, {4000, 78}, {3900, 65}, {3800, 50},
        {3700, 35}, {3600, 20}, {3500, 10}, {3400, 5}, {3300, 0},
    };
    if (mv >= t[0].mv) return 100;
    for (size_t i = 1; i < sizeof(t) / sizeof(t[0]); i++) {
        if (mv >= t[i].mv) {
            int span = t[i - 1].mv - t[i].mv;
            return (uint8_t)(t[i].pct + (t[i - 1].pct - t[i].pct) * (mv - t[i].mv) / span);
        }
    }
    return 0;
}

static void update_attr(uint32_t attr_id, esp_matter_attr_val_t v)
{
    esp_err_t err = attribute::update(s_endpoint, PowerSource::Id, attr_id, &v);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Update Attribut 0x%04" PRIx32 " fehlgeschlagen: %d", attr_id, err);
    }
}

/* Laeuft im Matter-Thread */
static void measure_and_publish(intptr_t)
{
    int vbat = read_mv(s_ch_vbat, s_cali_vbat) * 2;
    int vbus = read_mv(s_ch_vbus, s_cali_vbus) * 2;
    bool usb = vbus > 3000;
    uint8_t pct = mv_to_percent(vbat);

    /* Schwacher Akku: Helligkeit begrenzen (entlastet den Akku, verlaengert die Laufzeit).
     * Hysterese, weil die Spannung mit der geringeren Last wieder steigt. */
    if (vbat < CONFIG_LK_VBAT_WARN_MV && !usb) {
        light_driver_set_cap(CONFIG_LK_LOWBAT_MAX_PCT);
    } else if (vbat > CONFIG_LK_VBAT_WARN_RELEASE_MV || usb) {
        light_driver_set_cap(100);
    }

    /* Tiefentladeschutz mit Hysterese (S-8261 trennt erst bei 2,50 V). Die Kette blendet
     * dabei langsam aus (light_driver_set_inhibit), statt hart abzuschalten. */
    if (vbat < CONFIG_LK_VBAT_CUTOFF_MV && !usb) {
        if (!light_driver_is_inhibited()) {
            light_driver_set_inhibit(true);
            esp_matter_attr_val_t off = esp_matter_bool(false);
            attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &off);
        }
    } else if (vbat > CONFIG_LK_VBAT_RESUME_MV || usb) {
        light_driver_set_inhibit(false);
    }

    uint8_t level = kChargeOk;
    if (vbat < CONFIG_LK_VBAT_CUTOFF_MV) {
        level = kChargeCritical;
    } else if (vbat < CONFIG_LK_VBAT_WARN_MV) {
        level = kChargeWarning;
    }
    uint8_t state = !usb ? kStateNotCharging : (vbat >= 4150 ? kStateFull : kStateCharging);

    ESP_LOGI(TAG, "Vbat=%d mV (%u%%) Vbus=%d mV usb=%d level=%u", vbat, pct, vbus, usb, level);

    update_attr(PowerSource::Attributes::BatVoltage::Id, esp_matter_nullable_uint32(nullable<uint32_t>((uint32_t)vbat)));
    /* BatPercentRemaining ist in halben Prozent (0..200) */
    update_attr(PowerSource::Attributes::BatPercentRemaining::Id,
                esp_matter_nullable_uint8(nullable<uint8_t>((uint8_t)(pct * 2))));
    update_attr(PowerSource::Attributes::BatChargeLevel::Id, esp_matter_enum8(level));
    update_attr(PowerSource::Attributes::BatChargeState::Id, esp_matter_enum8(state));
    update_attr(PowerSource::Attributes::BatReplacementNeeded::Id, esp_matter_bool(level == kChargeCritical));
}

static void timer_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(measure_and_publish, 0));
}

esp_err_t battery_start(uint16_t endpoint_id)
{
    s_endpoint = endpoint_id;
    adc_unit_t u1, u2;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(CONFIG_LK_GPIO_VBAT_SENSE, &u1, &s_ch_vbat));
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(CONFIG_LK_GPIO_VBUS_SENSE, &u2, &s_ch_vbus));
    if (u1 != ADC_UNIT_1 || u2 != ADC_UNIT_1) {
        ESP_LOGE(TAG, "Sense-Pins muessen an ADC1 liegen");
        return ESP_ERR_INVALID_ARG;
    }
    adc_oneshot_unit_init_cfg_t ucfg = {};
    ucfg.unit_id = ADC_UNIT_1;
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&ucfg, &s_adc));
    adc_oneshot_chan_cfg_t ccfg = {};
    ccfg.atten = ADC_ATTEN_DB_12;
    ccfg.bitwidth = ADC_BITWIDTH_DEFAULT;
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, s_ch_vbat, &ccfg));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, s_ch_vbus, &ccfg));
    s_cali_vbat = make_cali(s_ch_vbat);
    s_cali_vbus = make_cali(s_ch_vbus);

    esp_timer_create_args_t args = {};
    args.callback = timer_cb;
    args.name = "battery";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_timer, (uint64_t)CONFIG_LK_BATTERY_INTERVAL_S * 1000000ULL));

    /* Erste Messung sofort */
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(measure_and_publish, 0));
    return ESP_OK;
}
