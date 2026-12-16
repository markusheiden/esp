/*
 * Battery monitoring and Matter Power Source cluster (Battery + Rechargeable).
 *
 * VBAT_SENSE = Vbat/2 (1M/1M), VBUS_SENSE = Vbus/2 (100k/100k).
 * Charge state from the charger's status outputs: STAT1 -> Schottky -> CHG_STAT (GPIO12, low = charging),
 * STAT2 -> Schottky -> DONE_STAT (GPIO5, low = full). The GPIO pull-ups are enabled only while USB is present:
 * without USB the charger is unpowered and its pins could leak the pull-up current (months of standby).
 * An esp_timer fires every CONFIG_LK_BATTERY_INTERVAL_S seconds; measurement and
 * attribute updates run via ScheduleWork in the Matter thread (stack lock held).
 *
 * Remaining runtime (BatTimeRemaining): estimated from charge level x capacity and a
 * current model (standby or MCU current + chain current * PWM share, scaled through the boost).
 * The board does not measure current; measure the values once and enter them in menuconfig.
 * On USB: null (the device does not discharge the battery then).
 *
 * Weak battery (< LK_VBAT_WARN_MV): brightness capped at LK_LOWBAT_MAX_PCT.
 * Empty battery (< LK_VBAT_CUTOFF_MV): chain fades out over LK_LOWBAT_OFF_FADE_MS.
 * Both limits apply with USB too: USB only reaches the chain through the charger (max. ~590 mA,
 * only ~10 % of that below ~3 V), so a nearly empty cell would still have to carry the boost load.
 * battery_init() checks the battery once before the light state is restored at startup.
 * While USB power is present the chip stays out of light sleep (PM lock): energy does not matter then,
 * and the USB-Serial-JTAG (log, esptool) only works while awake. CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION
 * alone is not enough: it watches the host's USB frames, which stop when macOS suspends the idle port.
 *
 * Note: while the chain is lit, Vbat sags under load. The percentage is therefore more
 * accurate when off; for the cut-off threshold the loaded value is the right one.
 */
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#include <driver/gpio.h>
#include <esp_rom_sys.h>
#include <esp_log.h>
#include <esp_pm.h>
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
static esp_timer_handle_t s_load_timer = nullptr;   /* debounced recomputation after a load change */
static bool s_sync_off = false;                     /* inhibited at startup: report OnOff = off once Matter runs */
static esp_pm_lock_handle_t s_usb_pm_lock = nullptr; /* no light sleep while USB power is present */
static bool s_usb_awake = false;

static constexpr uint32_t k_vled_mv = 4500;
static constexpr uint32_t k_load_debounce_ms = 2000;

/* Power Source enums (Matter specification) */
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
        ESP_LOGE(TAG, "Failed to create Power Source cluster");
        return ESP_FAIL;
    }
    /* Optional attributes shown by Apple Home / Home Assistant */
    /* esp-matter legacy data model: create_*(cluster, value, min, max) */
    cluster::power_source::attribute::create_bat_voltage(c, nullable<uint32_t>(), nullable<uint32_t>(0),
                                                         nullable<uint32_t>(5000));
    /* BatPercentRemaining in half percent: 0..200 */
    cluster::power_source::attribute::create_bat_percent_remaining(c, nullable<uint8_t>(), nullable<uint8_t>(0),
                                                                   nullable<uint8_t>(200));
    cluster::power_source::attribute::create_bat_present(c, true);
    cluster::power_source::attribute::create_bat_capacity(c, CONFIG_LK_BATTERY_CAPACITY_MAH, 0, 100000);
    /* Remaining runtime in seconds (null = unknown or on USB) */
    cluster::power_source::attribute::create_bat_time_remaining(c, nullable<uint32_t>(), nullable<uint32_t>(0),
                                                                nullable<uint32_t>(UINT32_MAX - 1));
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
        ESP_LOGW(TAG, "No ADC calibration for channel %d", ch);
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
            acc += raw * 3300 / 4095; /* rough approximation without calibration */
        }
    }
    return acc / n;
}

/* Li-ion open-circuit voltage curve (rough). Returns percent 0..100 */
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

/* Average battery current in uA according to the current model */
static uint32_t estimate_current_ua(int vbat_mv)
{
    uint32_t load = light_driver_load_permille();
    if (load == 0) {
        return CONFIG_LK_STANDBY_UA;
    }
    if (vbat_mv < 2500) {
        vbat_mv = 2500;
    }
    /* Chain current at 4.5 V -> battery input current: P_out / (Vbat * eta) */
    uint64_t chain_ua = (uint64_t)CONFIG_LK_CHAIN_CURRENT_MA * 1000u * load / 1000u;
    uint64_t bat_ua = chain_ua * k_vled_mv * 100u / ((uint64_t)vbat_mv * CONFIG_LK_BOOST_EFFICIENCY_PCT);
    return CONFIG_LK_MCU_ON_UA + (uint32_t)bat_ua;
}

/* Remaining runtime in s, coarsely rounded so that not every measurement triggers a report */
static uint32_t estimate_runtime_s(uint8_t pct, int vbat_mv)
{
    uint64_t rem_uah = (uint64_t)CONFIG_LK_BATTERY_CAPACITY_MAH * 1000u * pct / 100u;
    uint32_t i_ua = estimate_current_ua(vbat_mv);
    uint64_t s = rem_uah * 3600u / (i_ua ? i_ua : 1);
    uint64_t step = s < 2 * 3600 ? 60 : (s < 2 * 86400 ? 600 : 3600);
    s = (s + step / 2) / step * step;
    return s > UINT32_MAX - 1 ? UINT32_MAX - 1 : (uint32_t)s;
}

static void update_attr(uint32_t attr_id, esp_matter_attr_val_t v)
{
    esp_err_t err = attribute::update(s_endpoint, PowerSource::Id, attr_id, &v);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Updating attribute 0x%04" PRIx32 " failed: %d", attr_id, err);
    }
}

/* MCP73833 status (STAT1/STAT2, open drain, low = active):
 *   L/Hi-Z charging (preconditioning, fast charge, constant voltage)   Hi-Z/L charge complete
 *   Hi-Z/Hi-Z standby, shutdown, temperature fault (NTC outside ~2..46 degC) or timer fault   L/L test mode */
static uint8_t charger_state(bool usb)
{
    static bool s_pullups = false;
    if (!usb) {
        if (s_pullups) {
            gpio_pullup_dis((gpio_num_t)CONFIG_LK_GPIO_CHG_STAT);
            gpio_pullup_dis((gpio_num_t)CONFIG_LK_GPIO_DONE_STAT);
            s_pullups = false;
        }
        return kStateNotCharging;
    }
    if (!s_pullups) {
        gpio_pullup_en((gpio_num_t)CONFIG_LK_GPIO_CHG_STAT);
        gpio_pullup_en((gpio_num_t)CONFIG_LK_GPIO_DONE_STAT);
        s_pullups = true;
        esp_rom_delay_us(200); /* settle: internal pull-up ~45 kOhm against the diode/trace capacitance */
    }
    bool charging = gpio_get_level((gpio_num_t)CONFIG_LK_GPIO_CHG_STAT) == 0;
    bool full = gpio_get_level((gpio_num_t)CONFIG_LK_GPIO_DONE_STAT) == 0;
    if (charging && !full) {
        return kStateCharging;
    }
    if (full && !charging) {
        return kStateFull;
    }
    if (charging && full) {
        return kStateUnknown; /* test mode */
    }
    ESP_LOGW(TAG, "Charger idle with USB: standby, temperature fault (battery NTC) or timer fault");
    return kStateNotCharging;
}

/* Keep the chip awake while USB power is present (see header). Checked at every measurement,
 * so after plugging in it takes up to one interval until the log and esptool work. */
static void keep_awake_on_usb(bool usb)
{
    if (usb == s_usb_awake || !s_usb_pm_lock) {
        return;
    }
    if (usb) {
        esp_pm_lock_acquire(s_usb_pm_lock);
    } else {
        esp_pm_lock_release(s_usb_pm_lock);
    }
    s_usb_awake = usb;
    ESP_LOGI(TAG, "USB power %s: light sleep %s", usb ? "present" : "gone", usb ? "off" : "on");
}

/* Runs in the Matter thread */
static void measure_and_publish(intptr_t)
{
    int vbat = read_mv(s_ch_vbat, s_cali_vbat) * 2;
    int vbus = read_mv(s_ch_vbus, s_cali_vbus) * 2;
    bool usb = vbus > 3000;
    keep_awake_on_usb(usb);
    uint8_t pct = mv_to_percent(vbat);

    /* Weak battery: cap the brightness (reduces the load, extends the runtime).
     * Hysteresis, because the voltage recovers with the lower load. */
    if (vbat < CONFIG_LK_VBAT_WARN_MV) {
        light_driver_set_cap(CONFIG_LK_LOWBAT_MAX_PCT);
    } else if (vbat > CONFIG_LK_VBAT_WARN_RELEASE_MV) {
        light_driver_set_cap(100);
    }

    /* Deep-discharge protection with hysteresis (the S-8261 only disconnects at 2.50 V).
     * The chain fades out slowly (light_driver_set_inhibit) instead of switching off hard. */
    if (vbat < CONFIG_LK_VBAT_CUTOFF_MV) {
        if (!light_driver_is_inhibited()) {
            light_driver_set_inhibit(true);
            esp_matter_attr_val_t off = esp_matter_bool(false);
            attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &off);
        }
    } else if (vbat > CONFIG_LK_VBAT_RESUME_MV) {
        light_driver_set_inhibit(false);
    }
    /* Blocked at startup (battery_init): the restored OnOff may still say "on" */
    if (s_sync_off && light_driver_is_inhibited()) {
        esp_matter_attr_val_t off = esp_matter_bool(false);
        attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &off);
    }
    s_sync_off = false;

    uint8_t level = kChargeOk;
    if (vbat < CONFIG_LK_VBAT_CUTOFF_MV) {
        level = kChargeCritical;
    } else if (vbat < CONFIG_LK_VBAT_WARN_MV) {
        level = kChargeWarning;
    }
    uint8_t state = charger_state(usb);

    nullable<uint32_t> runtime;
    if (!usb) {
        runtime = nullable<uint32_t>(estimate_runtime_s(pct, vbat));
    }

    ESP_LOGI(TAG, "Vbat=%d mV (%u%%) Vbus=%d mV usb=%d charge_state=%u level=%u load=%" PRIu32
             " permille remaining=%" PRIu32 " min", vbat, pct, vbus, usb, state, level, light_driver_load_permille(), runtime.is_null() ? 0 : runtime.value() / 60);

    update_attr(PowerSource::Attributes::BatVoltage::Id, esp_matter_nullable_uint32(nullable<uint32_t>((uint32_t)vbat)));
    /* BatPercentRemaining is in half percent (0..200) */
    update_attr(PowerSource::Attributes::BatPercentRemaining::Id,
                esp_matter_nullable_uint8(nullable<uint8_t>((uint8_t)(pct * 2))));
    update_attr(PowerSource::Attributes::BatChargeLevel::Id, esp_matter_enum8(level));
    update_attr(PowerSource::Attributes::BatChargeState::Id, esp_matter_enum8(state));
    update_attr(PowerSource::Attributes::BatReplacementNeeded::Id, esp_matter_bool(level == kChargeCritical));
    update_attr(PowerSource::Attributes::BatTimeRemaining::Id, esp_matter_nullable_uint32(runtime));
}

static void timer_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(measure_and_publish, 0));
}

void battery_notify_load_change()
{
    /* Matter transitions produce many steps: recompute only 2 s after the last one.
     * By then the voltage has also settled under the new load. */
    if (s_load_timer) {
        esp_timer_stop(s_load_timer);
        esp_timer_start_once(s_load_timer, (uint64_t)k_load_debounce_ms * 1000ULL);
    }
}

esp_err_t battery_init()
{
    gpio_config_t io = {};
    io.pin_bit_mask = (1ULL << CONFIG_LK_GPIO_CHG_STAT) | (1ULL << CONFIG_LK_GPIO_DONE_STAT);
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE; /* enabled in charger_state() while USB is present */
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&io));
    adc_unit_t u1, u2;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(CONFIG_LK_GPIO_VBAT_SENSE, &u1, &s_ch_vbat));
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(CONFIG_LK_GPIO_VBUS_SENSE, &u2, &s_ch_vbus));
    if (u1 != ADC_UNIT_1 || u2 != ADC_UNIT_1) {
        ESP_LOGE(TAG, "Sense pins must be on ADC1");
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
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "usb_power", &s_usb_pm_lock));
    keep_awake_on_usb(read_mv(s_ch_vbus, s_cali_vbus) * 2 > 3000);

    /* Check the battery before the light state is restored: the chain is still off, so this is the
     * unloaded voltage. A nearly empty cell must not be loaded with the restored "on" (USB or not). */
    int vbat = read_mv(s_ch_vbat, s_cali_vbat) * 2;
    if (vbat < CONFIG_LK_VBAT_CUTOFF_MV) {
        ESP_LOGW(TAG, "Vbat=%d mV at startup: chain blocked until %d mV", vbat, CONFIG_LK_VBAT_RESUME_MV);
        light_driver_set_inhibit(true);
        s_sync_off = true;
    } else if (vbat < CONFIG_LK_VBAT_WARN_MV) {
        light_driver_set_cap(CONFIG_LK_LOWBAT_MAX_PCT);
    }
    return ESP_OK;
}

esp_err_t battery_start(uint16_t endpoint_id)
{
    s_endpoint = endpoint_id;
    esp_timer_create_args_t args = {};
    args.callback = timer_cb;
    args.name = "battery";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_timer, (uint64_t)CONFIG_LK_BATTERY_INTERVAL_S * 1000000ULL));
    args.name = "battery_load";
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_load_timer));

    /* First measurement right away */
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(measure_and_publish, 0));
    return ESP_OK;
}
