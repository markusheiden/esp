/*
 * Battery monitoring, charging rules and the Matter Power Source cluster (Battery + Rechargeable).
 *
 * Sources: fuel gauge MAX17260 (cell voltage, current, state of charge, time to empty/full, cell
 * temperature), charger BQ25628E (USB present, charge phase, faults), USB-C CC lines (how
 * much current the source offers; read with the ADC, polled every second while USB is present). Gauge and
 * charger share the open-drain interrupt line INT_N.
 *
 * A task measures every LK_BATTERY_INTERVAL_S, on INT_N (plug, unplug, charge phase, fault) and 2 s
 * after a load change; the I2C transfers block, so they stay out of the Matter thread. The result
 * is published via ScheduleWork in the Matter thread (stack lock held), which also applies the limits.
 *
 * Charging rules: at every start, every interrupt and every measurement the charger gets charge
 * current, charge voltage and the input limit again (charger_apply). Default charge voltage
 * LK_CHARGE_MV (cell life); holding the mode button charges to LK_CHARGE_FULL_MV until unplugged, at most
 * for LK_FULL_CHARGE_MAX_H: a board that stays on USB returns to the daily voltage by itself.
 * The percentage is scaled so that a cell charged to the default voltage reads 100 %.
 *
 * Weak battery (LK_WARN_PCT on the gauge): brightness capped at LK_LOWBAT_MAX_PCT. The percentage counts,
 * because the voltage sags under load (a 1 A strip would be capped with a third of the charge left); only
 * without a gauge LK_VBAT_WARN_MV decides.
 * Empty battery (< LK_VBAT_CUTOFF_MV): strip fades out over LK_LOWBAT_OFF_FADE_MS.
 * Reserve: at LK_RESERVE_PCT (gauge) the strip already switches off, so that the standby current has weeks
 * before the cell is empty; allowed again from LK_RESERVE_RELEASE_PCT. Without a gauge only the voltage counts
 * (it sags too much under load for a percentage).
 * With USB power the converter is fed from the power path and the limits do not apply, unless the strip takes
 * more than the source delivers: the charger then adds current from the cell, and a cell that is already weak
 * would be emptied down to the protection circuit. If the gauge shows that, the limits apply on USB as well,
 * until LK_WARN_RELEASE_PCT or the unplug.
 * While USB power is present the chip stays out of light sleep (PM lock): energy does not matter
 * then, and the USB-Serial-JTAG (log, esptool) only works while awake.
 *
 * Without a readable gauge (no cell, fault) the voltage comes from the charger's ADC and the
 * percentage from a voltage table.
 */
#include <driver/gpio.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>
#include <inttypes.h>
#include <string.h>

#include <esp_matter.h>
#include <platform/PlatformManager.h>
#include <app_priv.h>

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "battery";

static uint16_t s_endpoint = 0;
static TaskHandle_t s_task = nullptr;
static esp_timer_handle_t s_load_timer = nullptr;   /* debounced measurement after a load change */
static bool s_sync_off = false;                     /* inhibited at startup: report OnOff = off once Matter runs */
static esp_pm_lock_handle_t s_usb_pm_lock = nullptr; /* no light sleep while USB power is present */
static bool s_usb_awake = false;
static bool s_last_usb = false;
static int64_t s_usb_since_us = 0;                  /* plug-in as seen by the measurement */
static bool s_usb_weak = false;                     /* the source is too weak for the strip, see usb_weak_wanted() */
static bool s_capped = false;                       /* brightness cap active */
static std::atomic<int64_t> s_full_since_us{0};     /* start of the requested full charge */
static uint32_t s_src_seen_ma = 0;                  /* what the CC lines told at the last measurement */
static constexpr uint32_t k_load_debounce_ms = 2000;
/* the brightness cap comes before the switch-off, and a weak USB source is released last */
static_assert(CONFIG_LK_WARN_RELEASE_PCT > CONFIG_LK_WARN_PCT && CONFIG_LK_WARN_RELEASE_PCT >= CONFIG_LK_RESERVE_RELEASE_PCT);
static constexpr int k_usb_drain_ma = 50;           /* cell current that counts as discharging on USB */
static constexpr int64_t k_usb_settle_us = 5000000; /* after plug-in: source detection, input limit, charge start */

/* Power Source enums (Matter specification) */
enum : uint8_t { kStatusActive = 1 };
enum : uint8_t { kChargeOk = 0, kChargeWarning = 1, kChargeCritical = 2 };
enum : uint8_t { kReplaceUserReplaceable = 2 };
enum : uint8_t { kStateUnknown = 0, kStateCharging = 1, kStateFull = 2, kStateNotCharging = 3 };

/* One measurement, handed from the task to the Matter thread */
typedef struct {
    bool have_cell;
    bool have_gauge;
    bool usb;
    bool limits; /* the cell has to be protected: on battery, or on USB with a source that is too weak */
    int vbat_mv, ibat_ma;
    uint8_t pct;
    uint8_t state;
    bool has_runtime;
    uint32_t runtime_s;
    bool has_ttf;
    uint32_t ttf_s;
} reading_t;
static reading_t s_reading;

esp_err_t battery_add_cluster(endpoint_t *endpoint)
{
    cluster::power_source::config_t cfg;
    cfg.status = kStatusActive;
    cfg.order = 0;
    strncpy(cfg.description, "Li-Ion 1S", sizeof(cfg.description) - 1);
    cfg.feature_flags = cluster::power_source::feature::battery::get_id() |
                        cluster::power_source::feature::rechargeable::get_id();
    cfg.features.battery.bat_charge_level = kChargeOk;
    cfg.features.battery.bat_replacement_needed = false; /* stays false: an empty cell is charged, not replaced */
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
    cluster::power_source::attribute::create_bat_time_to_full_charge(c, nullable<uint32_t>(), nullable<uint32_t>(0),
                                                                     nullable<uint32_t>(UINT32_MAX - 1));
    return ESP_OK;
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

/* BatVoltage has the quality "changes omitted": the spec forbids reporting changes to subscribers, a
 * controller reads the value when it wants it. attribute::update() would report every millivolt, so only
 * store it. ESP_ERR_NOT_FINISHED = value unchanged. */
static void store_voltage(nullable<uint32_t> vbat_mv)
{
    esp_matter_attr_val_t v = esp_matter_nullable_uint32(vbat_mv);
    esp_err_t err = attribute::set_val(
        attribute::get(s_endpoint, PowerSource::Id, PowerSource::Attributes::BatVoltage::Id), &v, false);
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) {
        ESP_LOGW(TAG, "Storing BatVoltage failed: %d", err);
    }
}

/* Times in s, coarsely rounded so that not every measurement triggers a report */
static nullable<uint32_t> rounded(bool valid, uint32_t s)
{
    if (!valid) {
        return nullable<uint32_t>();
    }
    const uint32_t step = s < 2 * 3600 ? 60 : s < 2 * 86400 ? 600 : 3600;
    return nullable<uint32_t>(s / step * step);
}

static void update_attr(uint32_t attr_id, esp_matter_attr_val_t v)
{
    esp_err_t err = attribute::update(s_endpoint, PowerSource::Id, attr_id, &v);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Updating attribute 0x%04" PRIx32 " failed: %d", attr_id, err);
    }
}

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

/* Battery current expected with the strip lit at its present setting (for the remaining runtime) */
static uint32_t expected_load_ma(int vbat_mv, uint32_t load_permille)
{
    int vled = 0;
    light_driver_get_status(&vled, nullptr, nullptr);
    if (vled < 2500) {
        vled = 4000; /* not lit: assume a typical strip voltage */
    }
    if (vbat_mv < 3000) {
        vbat_mv = 3000;
    }
    uint32_t strip_ma = (uint32_t)light_driver_get_max_ma() * load_permille / 1000u;
    return strip_ma * (uint32_t)vled / (uint32_t)vbat_mv * 100u / CONFIG_LK_CONVERTER_EFFICIENCY_PCT +
           CONFIG_LK_BASE_CURRENT_MA;
}

/* Pure decision: brightness cap for a weak cell, hysteresis in "capped" */
static bool weak_wanted(bool capped, bool have_gauge, int vbat_mv, uint8_t pct)
{
    if (have_gauge ? pct <= CONFIG_LK_WARN_PCT : vbat_mv < CONFIG_LK_VBAT_WARN_MV) {
        return true;
    }
    if (have_gauge ? pct >= CONFIG_LK_WARN_RELEASE_PCT : vbat_mv > CONFIG_LK_VBAT_WARN_RELEASE_MV) {
        return false;
    }
    return capped;
}

/* Pure decision: USB is present, but the cell is weak and being discharged. Holds until the cell has
 * recovered: with the limits active the cell charges again, and without the memory they would come and go. */
static bool usb_weak_wanted(bool weak, bool settled, int cell_ma, uint8_t pct)
{
    if (pct >= CONFIG_LK_WARN_RELEASE_PCT) {
        return false;
    }
    return weak || (settled && cell_ma < -k_usb_drain_ma);
}

/* Pure decision: strip off for an empty cell, hysteresis in "blocked" */
static bool empty_wanted(bool blocked, bool have_gauge, int vbat_mv, uint8_t pct)
{
    if (vbat_mv < CONFIG_LK_VBAT_CUTOFF_MV || (have_gauge && CONFIG_LK_RESERVE_PCT > 0 && pct <= CONFIG_LK_RESERVE_PCT)) {
        return true;
    }
    if (vbat_mv > CONFIG_LK_VBAT_RESUME_MV && (!have_gauge || pct >= CONFIG_LK_RESERVE_RELEASE_PCT)) {
        return false;
    }
    return blocked;
}

/* Applies the limits to the strip. Matter thread (or before Matter starts). */
static void apply_limits(const reading_t &r)
{
    if (!r.limits) {
        /* fed from USB through the power path (or no cell to protect) */
        s_capped = false;
        light_driver_set_cap(100);
        if (r.usb) {
            light_driver_set_inhibit(false);
        }
        return;
    }
    s_capped = weak_wanted(s_capped, r.have_gauge, r.vbat_mv, r.pct);
    light_driver_set_cap(s_capped ? CONFIG_LK_LOWBAT_MAX_PCT : 100);
    light_driver_set_inhibit(empty_wanted(light_driver_is_inhibited(), r.have_gauge, r.vbat_mv, r.pct));
}

/* Blocking measurement: battery task, or app_main before Matter starts */
static void measure(reading_t *r, uint32_t load_permille)
{
    *r = {};
    /* USB source and charger settings first: they must be right even if the rest fails */
    charger_status_t cs = {};
    bool usb = charger_usb_present();
    uint32_t src_ma = usbc_source_ma();
    s_src_seen_ma = src_ma;
    if (usb && src_ma == 0) {
        src_ma = CONFIG_LK_INPUT_LIMIT_DEFAULT_MA; /* not confirmed yet (first reading after plugging in) */
    }
    if (!usb && s_last_usb && charger_full_charge()) {
        charger_set_full_charge(false); /* "charge to 100 %" ends with the unplug */
    } else if (charger_full_charge() &&
               esp_timer_get_time() - s_full_since_us.load() > CONFIG_LK_FULL_CHARGE_MAX_H * 3600LL * 1000000LL) {
        ESP_LOGI(TAG, "Full charge ends after %d h on USB", CONFIG_LK_FULL_CHARGE_MAX_H);
        charger_set_full_charge(false);
    }
    charger_apply(usb ? src_ma : CONFIG_LK_INPUT_LIMIT_DEFAULT_MA);

    gauge_data_t g = {};
    bool have_gauge = gauge_read(&g);
    charger_read(&cs, !have_gauge);
    usb = cs.usb;
    r->usb = usb;
    r->have_cell = have_gauge || (cs.vbat_mv > 2500 && !usb);
    r->have_gauge = have_gauge;
    r->vbat_mv = have_gauge ? g.mv : cs.vbat_mv;
    r->ibat_ma = have_gauge ? g.ma : 0;

    int pct;
    if (have_gauge) {
        pct = g.soc_x10 / 10;
        if (!charger_full_charge()) {
            pct = pct * 100 / CONFIG_LK_REDUCED_FULL_SOC_PCT;
        }
    } else {
        pct = mv_to_percent(r->vbat_mv);
    }
    r->pct = (uint8_t)(pct > 100 ? 100 : pct < 0 ? 0 : pct);

    const int64_t now = esp_timer_get_time();
    if (usb && !s_last_usb) {
        s_usb_since_us = now;
    }
    const bool weak = usb && have_gauge &&
                      usb_weak_wanted(s_usb_weak, now - s_usb_since_us > k_usb_settle_us, r->ibat_ma, r->pct);
    if (weak != s_usb_weak) {
        ESP_LOGW(TAG, "USB source %s", weak ? "too weak for the strip, the cell is drained: limits apply" : "limits released");
        s_usb_weak = weak;
    }
    r->limits = r->have_cell && (!usb || weak);

    if (!usb) {
        r->state = kStateNotCharging;
    } else if (cs.charge == CHARGE_PRE || cs.charge == CHARGE_FAST) {
        r->state = kStateCharging;
    } else if (cs.charge == CHARGE_DONE) {
        r->state = kStateFull;
    } else {
        r->state = kStateNotCharging; /* fault, temperature outside the window, or charging disabled */
    }

    /* Remaining runtime: lit -> the gauge's time to empty at the present current; off -> the time the
     * strip would run at its present brightness setting (gauge "at rate"). Null on USB. */
    if (!usb && have_gauge) {
        if (load_permille > 0 && g.tte_s > 0) {
            r->has_runtime = true;
            r->runtime_s = g.tte_s;
        } else if (load_permille == 0) {
            uint32_t s = gauge_time_at_rate_s(expected_load_ma(g.mv, 1000));
            r->has_runtime = s > 0;
            r->runtime_s = s;
        }
        /* the gauge counts down to an empty cell, the strip switches off at the reserve */
        r->runtime_s = r->pct > CONFIG_LK_RESERVE_PCT
                           ? (uint32_t)((uint64_t)r->runtime_s * (r->pct - CONFIG_LK_RESERVE_PCT) / r->pct) : 0;
    }
    if (usb && have_gauge && r->state == kStateCharging && g.ttf_s > 0) {
        r->has_ttf = true;
        r->ttf_s = g.ttf_s;
    }

    ESP_LOGI(TAG, "cell %d mV %d mA soc %d.%d%% -> %u%% (%d/%d mAh, %d degC, %d.%02d cycles) usb=%d src=%" PRIu32
             " mA phase=%d fault=0x%02x%s%s load=%" PRIu32 " permille",
             r->vbat_mv, r->ibat_ma, g.soc_x10 / 10, g.soc_x10 % 10, r->pct, g.remaining_mah, g.full_mah, g.temp_c,
             g.cycles_x100 / 100, g.cycles_x100 % 100, usb, src_ma, (int)cs.charge, cs.fault,
             cs.thermal_regulation ? " THERMAL" : "", have_gauge ? "" : " NO-GAUGE", load_permille);
    if (cs.ntc_fault) {
        ESP_LOGW(TAG, "Cell temperature outside the charge window (NTC fault %u)", cs.ntc_fault);
    }
    s_last_usb = usb;
}

/* Matter thread */
static void publish_work(intptr_t)
{
    const reading_t r = s_reading;
    keep_awake_on_usb(r.usb);
    bool was_inhibited = light_driver_is_inhibited();
    apply_limits(r);
    if ((light_driver_is_inhibited() && !was_inhibited) || (s_sync_off && light_driver_is_inhibited())) {
        /* the restored or current OnOff may still say "on" */
        esp_matter_attr_val_t off = esp_matter_bool(false);
        attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &off);
    }
    s_sync_off = false;

    uint8_t level = kChargeOk;
    if (r.limits) {
        if (light_driver_is_inhibited()) {
            level = kChargeCritical;
        } else if (s_capped) {
            level = kChargeWarning;
        }
    }
    update_attr(PowerSource::Attributes::BatPresent::Id, esp_matter_bool(r.have_cell));
    store_voltage(r.have_cell ? nullable<uint32_t>((uint32_t)r.vbat_mv) : nullable<uint32_t>());
    /* BatPercentRemaining is in half percent (0..200) */
    update_attr(PowerSource::Attributes::BatPercentRemaining::Id,
                esp_matter_nullable_uint8(r.have_cell ? nullable<uint8_t>((uint8_t)(r.pct * 2)) : nullable<uint8_t>()));
    update_attr(PowerSource::Attributes::BatChargeLevel::Id, esp_matter_enum8(level));
    update_attr(PowerSource::Attributes::BatChargeState::Id, esp_matter_enum8(r.state));
    update_attr(PowerSource::Attributes::BatTimeRemaining::Id,
                esp_matter_nullable_uint32(rounded(r.has_runtime, r.runtime_s)));
    update_attr(PowerSource::Attributes::BatTimeToFullCharge::Id,
                esp_matter_nullable_uint32(rounded(r.has_ttf, r.ttf_s)));
}

/* INT_N is level-triggered (a level also wakes from light sleep): the ISR masks it, the task handles
 * the event and unmasks it again. */
static void IRAM_ATTR int_isr(void *)
{
    gpio_intr_disable((gpio_num_t)CONFIG_LK_GPIO_INT_N);
    BaseType_t woken = pdFALSE;
    if (s_task) {
        xTaskNotifyFromISR(s_task, 2, eSetBits, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
/* The charger's interrupt is a single 256 us low pulse (BQ25628E datasheet). It wakes the chip, but is over
 * before the GPIO interrupt works again, so int_isr() never runs: ask the wake-up logic, which remembers the
 * pin. Called from the idle task with interrupts off, must not block. ESP-IDF also calls it when it skipped
 * the sleep (slept_us = 0); the pin of the previous wake-up would then count again. */
static esp_err_t light_sleep_exit_cb(int64_t slept_us, void *)
{
    if (slept_us > 0 && s_task && (esp_sleep_get_ext1_wakeup_status() & (1ULL << CONFIG_LK_GPIO_INT_N))) {
        xTaskNotifyFromISR(s_task, 2, eSetBits, nullptr); /* runs when the idle task resumes the scheduler */
    }
    return ESP_OK;
}
#endif

static void battery_task(void *)
{
    int polls = 0;
    for (;;) {
        uint32_t why = 0;
        /* With USB power the chip is awake anyway: look at the CC lines every second, because a source may
         * change what it offers (no interrupt for that). Without USB: sleep through the whole interval. */
        const TickType_t wait = pdMS_TO_TICKS(s_last_usb ? 1000 : CONFIG_LK_BATTERY_INTERVAL_S * 1000);
        if (xTaskNotifyWait(0, UINT32_MAX, &why, wait) == pdFALSE && s_last_usb &&
            ++polls < CONFIG_LK_BATTERY_INTERVAL_S && usbc_source_ma() == s_src_seen_ma) {
            continue;
        }
        polls = 0;
        if (why & 2) {
            /* plug-in: let the CC line settle (the source debounces 100..200 ms before it switches VBUS on) */
            vTaskDelay(pdMS_TO_TICKS(400));
        }
        reading_t r;
        measure(&r, light_driver_load_permille());
        s_reading = r;
        LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(publish_work, 0));
        if (why & 2) {
            if (gpio_get_level((gpio_num_t)CONFIG_LK_GPIO_INT_N) == 0) {
                /* still held low (e.g. a gauge alert): do not spin */
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
            gpio_intr_enable((gpio_num_t)CONFIG_LK_GPIO_INT_N);
        }
    }
}

static void load_timer_cb(void *)
{
    if (s_task) {
        xTaskNotify(s_task, 1, eSetBits);
    }
}

void battery_notify_load_change()
{
    /* Matter transitions produce many steps: measure only 2 s after the last one.
     * By then the voltage has also settled under the new load. */
    if (s_load_timer) {
        esp_timer_stop(s_load_timer);
        esp_timer_start_once(s_load_timer, (uint64_t)k_load_debounce_ms * 1000ULL);
    }
}

bool battery_toggle_full_charge()
{
    bool full = !charger_full_charge();
    s_full_since_us = esp_timer_get_time();
    charger_set_full_charge(full);
    if (s_task) {
        xTaskNotify(s_task, 1, eSetBits);
    }
    return full;
}

esp_err_t battery_init()
{
    ESP_ERROR_CHECK(i2c_bus_init());
    /* The charger comes first: from here on its limits are the cell's, not the chip defaults */
    charger_init();
    usbc_init();
    gauge_init();
#if CONFIG_PM_ENABLE
    esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "usb_power", &s_usb_pm_lock);
#endif
    reading_t r;
    measure(&r, 0);
    s_reading = r;
    keep_awake_on_usb(r.usb);
    apply_limits(r);
    s_sync_off = light_driver_is_inhibited();
    return ESP_OK;
}

esp_err_t battery_start(uint16_t endpoint_id)
{
    s_endpoint = endpoint_id;
    esp_timer_create_args_t args = {};
    args.callback = load_timer_cb;
    args.name = "battery_load";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_load_timer));
    if (xTaskCreate(battery_task, "battery", 4096, nullptr, 4, &s_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << CONFIG_LK_GPIO_INT_N;
    io.mode = GPIO_MODE_INPUT;
    io.intr_type = GPIO_INTR_LOW_LEVEL; /* R13 pulls the line up on the board */
    ESP_ERROR_CHECK(gpio_config(&io));
    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) { /* already installed by the button component */
        return err;
    }
    ESP_ERROR_CHECK(gpio_isr_handler_add((gpio_num_t)CONFIG_LK_GPIO_INT_N, int_isr, nullptr));
    /* wake from light sleep, the same way the button component does it */
    gpio_wakeup_enable((gpio_num_t)CONFIG_LK_GPIO_INT_N, GPIO_INTR_LOW_LEVEL);
#if CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP && SOC_PM_SUPPORT_EXT1_WAKEUP
    esp_sleep_enable_ext1_wakeup_io(1ULL << CONFIG_LK_GPIO_INT_N, ESP_EXT1_WAKEUP_ANY_LOW);
#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
    esp_pm_sleep_cbs_register_config_t cbs = {};
    cbs.exit_cb = light_sleep_exit_cb;
    ESP_ERROR_CHECK(esp_pm_light_sleep_register_cbs(&cbs));
#endif
#else
    esp_sleep_enable_gpio_wakeup();
#endif

    /* First publication right away (the reading from battery_init) */
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(publish_work, 0));
    return ESP_OK;
}
