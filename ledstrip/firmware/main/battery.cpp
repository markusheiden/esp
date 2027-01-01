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
 * The board does not measure current. It learns the chain current from the discharge (battery_model.h), starting
 * with LK_CHAIN_CURRENT_MA, and keeps it in NVS.
 * On USB: null (the device does not discharge the battery then).
 *
 * Weak battery (< LK_VBAT_WARN_MV): brightness capped at LK_LOWBAT_MAX_PCT, see s_capped for the end of it.
 * Empty battery (< LK_VBAT_CUTOFF_MV): chain fades out over LK_LOWBAT_OFF_FADE_MS.
 * Both limits apply with USB too: USB only reaches the chain through the charger (max. ~590 mA,
 * only ~10 % of that below ~3 V), so a nearly empty cell would still have to carry the boost load.
 * battery_init() checks the battery once before the light state is restored at startup.
 * Reserve: on battery the chain already switches off at LK_RESERVE_PCT (corrected percentage), so that the
 * standby current has weeks before the cell is empty, and is allowed again from LK_RESERVE_RELEASE_PCT or
 * while USB charges the cell. LK_VBAT_CUTOFF_MV stays as the safety net underneath.
 *
 * Charge hold (needs a rework: D5 removed, wire from its DONE_STAT pad to THERM at TH1): the MCP73833 always
 * charges to 4.2 V and recharges at 4.05 V, which ages a cell that stays on USB for months. With the wire the
 * firmware can pause it: THERM below 0.25 V suspends the charge. After LK_USB_HOLD_AFTER_H on USB the cell is
 * kept between LK_USB_HOLD_START_MV and LK_USB_HOLD_STOP_MV; before that, and after every plug-in, it is
 * charged fully. The rework is recognized by itself (therm_wired); without it nothing changes.
 * While USB power is present the chip stays out of light sleep (PM lock): energy does not matter then,
 * and the USB-Serial-JTAG (log, esptool) only works while awake. CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION
 * alone is not enough: it watches the host's USB frames, which stop when macOS suspends the idle port.
 * Without USB power the USB pads and the pull-up on D+ are off: the pull-up would feed ~2.5 V into VBUS through the ESD
 * diode in U6, and a USB-C port only switches VBUS on while it is below 0.8 V (direct connection to a Mac
 * or a USB-C charger; ports with permanent VBUS do not care).
 *
 * Sag correction: under load Vbat sags by R x I (cell, holder, Q3, trace). R is learned at every
 * switch-on from fully off on battery: Vbat just before the boost starts vs. 2 s after the fade-in (load
 * timer), divided by the modelled battery current; averaged with the previous value. Kept in NVS as the
 * voltage drop itself, so that R follows when the chain current is learned.
 * On battery the percentage and the weak-battery cap use Vbat + R x I; the cut-off uses the raw
 * loaded Vbat (the safe signal). On USB with the chain lit the battery current is unknown (the
 * charger supplies part of it), so the percentage holds the last value measured with the chain off.
 * USB is checked every LK_USB_CHECK_INTERVAL_S, so a change shows within seconds. No pin can do this with an interrupt:
 * VBUS_SENSE (GPIO4) cannot wake the chip while light sleep powers the peripherals down, only GPIO8..14 can. The check
 * costs little: its timer never wakes the chip, it runs when the radio poll does (skip_unhandled_events).
 *
 * Standby: the ADC unit exists only during a measurement (read_mv), because ESP-IDF keeps the peripheral and the radio
 * domain powered in light sleep as long as a unit exists (ESP32-H2 datasheet: 25 uA with both off, 85 uA with only the
 * radio off). Without its power the USB controller forgets that its pull-up is off, see usb_pads_on_wake().
 */
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#include <driver/gpio.h>
#include <hal/usb_serial_jtag_ll.h>
#include <esp_private/esp_pmu.h>
#include <esp_private/sleep_event.h>
#include <esp_rom_sys.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_attr.h>
#include <esp_timer.h>
#include <nvs.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <esp_matter.h>
#include <platform/PlatformManager.h>
#include <app_priv.h>
#include "battery_model.h"

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "battery";

static bool s_ready = false;        /* battery_init() has set up the measurement */
static adc_channel_t s_ch_vbat, s_ch_vbus, s_ch_done;
static adc_cali_handle_t s_cali_vbat = nullptr, s_cali_vbus = nullptr, s_cali_done = nullptr;
static uint16_t s_endpoint = 0;
static esp_timer_handle_t s_timer = nullptr;
static esp_timer_handle_t s_load_timer = nullptr;   /* debounced recomputation after a load change */
static bool s_sync_off = false;                     /* inhibited at startup: report OnOff = off once Matter runs */
static esp_pm_lock_handle_t s_usb_pm_lock = nullptr; /* no light sleep while USB power is present */
static bool s_usb_awake = false;
static esp_timer_handle_t s_usb_timer = nullptr;    /* USB check between the measurements */
static bool s_last_usb = false;
static esp_timer_handle_t s_usb_connect_timer = nullptr;
static constexpr int k_usb_checks = 10;
static int s_usb_checks = 0;                        /* checks left for a computer to answer, see below */
static uint32_t s_usb_frame = 0;                    /* number of the last USB frame when the pull-up went on */
static bool s_charging = false;                     /* at the last measurement */

/* Charge hold (see header) */
static bool s_therm_wired = false;  /* DONE_STAT is connected to the charger's THERM pin */
static bool s_charge_hold = false;  /* charging paused */
static int64_t s_usb_since_us = 0;  /* start of the present USB connection, 0 = no USB */
static int64_t s_charge_since_us = 0; /* plugged in or last pause ended */
static constexpr int64_t k_min_charge_us = 45 * 60 * 1000000LL; /* ~12 % at 590 mA */
static constexpr int k_therm_min_mv = 180;
static constexpr int k_recharge_mv = 4000; /* a full cell is recharged at 4.05 V (typ.) */

/* Sag correction (see header) */
static battery_model::Sag s_sag;    /* learned voltage drop */
static int32_t s_r_mohm = CONFIG_LK_BAT_R_DEFAULT_MOHM; /* follows from s_sag and s_estimate */
static bool s_sag_fresh = false;    /* s_sag was measured during the present discharge */
static bool s_sag_rough = false;    /* s_sag is only an estimate, see estimate_sag() */
static int s_off_mv = 0;            /* last Vbat with the chain off, without the lift by the charge current, 0 = none */
static double s_off_s = 0;
static constexpr double k_off_max_s = 2 * 3600; /* so long it still says something about the cell */
static constexpr int k_charge_lift_mv = 100;    /* 590 mA through cell and holder, roughly */
static int s_learn_rest_mv = 0;     /* unloaded Vbat at the last switch-on on battery, 0 = nothing to learn */
static int64_t s_learn_at_us = 0;
static int s_rest_pct = -1;         /* last percentage with the chain off */
static constexpr int32_t k_r_min_mohm = 10, k_r_max_mohm = 10000;
static constexpr int k_learn_min_drop_mv = 15, k_learn_max_drop_mv = 600;
static constexpr uint32_t k_learn_min_load_ppm = 30000; /* ~24 % in the app */
static constexpr int64_t k_learn_window_us = 15 * 1000000LL;
static const char *k_nvs_ns = "battery", *k_nvs_learned = "learned", *k_nvs_r_old = "r_mohm";

/* Chain current at 100 % duty (battery_model.h) */
static battery_model::Estimate s_estimate;
static battery_model::ChainLearner s_learner;

/* Voltage and load only belong together once a fade has ended and Vbat has settled */
static constexpr uint32_t k_load_debounce_ms = 2000;
static double s_settled_s = -1e9;   /* from then on */
static double s_measured_s = -1e9;
static constexpr double k_max_skip_s = 120; /* measure at least this often while the load keeps changing */

/* Weak-battery cap. The cap relieves the cell, so Vbat rises although the cell is no fuller: while lit it only ends
 * after a while and well above the limit, otherwise a strong strip would pump between dimmed and bright. */
static bool s_capped = false;
static double s_capped_s = 0;
static constexpr double k_cap_min_s = 30 * 60;
static constexpr int k_cap_lit_extra_mv = 100;
static constexpr int k_cap_raw_extra_mv = 100; /* dim a strong strip before its sag reaches the cut-off */
static constexpr int k_cap_full_extra_mv = 150; /* the cap only ends if full brightness would stay above that */
static constexpr int k_lit_min_mv = 3000;      /* below, switch off at once without trying the cap first */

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

/* pulldown: measure against the internal pull-down of this pin (setting up the channel switches it off) */
static int read_mv(adc_channel_t ch, adc_cali_handle_t cali, gpio_num_t pulldown = GPIO_NUM_NC)
{
    static int s_last_mv[8] = {};   /* per channel, in case the ADC is not available */
    adc_oneshot_unit_handle_t adc = nullptr;
    adc_oneshot_unit_init_cfg_t ucfg = {};
    ucfg.unit_id = ADC_UNIT_1;
    esp_err_t err = adc_oneshot_new_unit(&ucfg, &adc);
    if (err == ESP_OK) {
        adc_oneshot_chan_cfg_t ccfg = {};
        ccfg.atten = ADC_ATTEN_DB_12;
        ccfg.bitwidth = ADC_BITWIDTH_DEFAULT;
        err = adc_oneshot_config_channel(adc, ch, &ccfg);
        if (pulldown != GPIO_NUM_NC) {
            gpio_pulldown_en(pulldown);
            esp_rom_delay_us(200);
        }
        int raw = 0, acc = 0;
        const int n = 8;
        if (err == ESP_OK) {
            err = adc_oneshot_read(adc, ch, &raw); /* first conversion after power-on: not used */
        }
        for (int i = 0; i < n && err == ESP_OK; i++) {
            int mv = 0;
            err = adc_oneshot_read(adc, ch, &raw);
            if (!cali || adc_cali_raw_to_voltage(cali, raw, &mv) != ESP_OK) {
                mv = raw * 3300 / 4095; /* rough approximation without calibration */
            }
            acc += mv;
        }
        adc_oneshot_del_unit(adc);
        if (err == ESP_OK) {
            s_last_mv[ch] = acc / n;
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC channel %d: error 0x%x, using the last value", (int)ch, err);
    }
    return s_last_mv[ch];
}

/* Unloaded Vbat -> percent 0..100 */
static uint8_t mv_to_percent(int mv)
{
    return (uint8_t)(battery_model::soc_permille(mv) / 10 + 1e-6);
}

/* Average battery current in uA according to the current model */
static uint32_t estimate_current_ua(int vbat_mv)
{
    return (uint32_t)(s_estimate.m.battery_ma(light_driver_load_ppm(), vbat_mv) * 1000);
}

/* Modelled battery current of the chain (incl. the MCU being awake) above standby, mA */
static int32_t load_current_ma(int vbat_mv)
{
    uint32_t ua = estimate_current_ua(vbat_mv);
    return ua > CONFIG_LK_STANDBY_UA ? (int32_t)((ua - CONFIG_LK_STANDBY_UA) / 1000u) : 0;
}

static void set_learned_r()
{
    double r = s_sag.drop_mv > 0 ? s_sag.r_mohm(s_estimate.m) : CONFIG_LK_BAT_R_DEFAULT_MOHM;
    s_r_mohm = r < k_r_min_mohm ? k_r_min_mohm : r > k_r_max_mohm ? k_r_max_mohm : (int32_t)(r + 0.5);
}

/* NVS: one blob, so that the values always belong together, with the constants they were calculated with */
struct stored_t {
    uint32_t version; /* 2; 1: base current of a chip that stayed awake while lit (until 0.4.13) */
    float drop_mv, drop_ppm, drop_vbat_mv;            /* s_sag */
    float base_ma, chain_ma, var_base, cov, var_chain; /* s_estimate, var_chain 0 = not learned */
    float capacity_mah, efficiency_pct;
};

static void store_learned()
{
    const battery_model::Estimate &e = s_estimate;
    stored_t v = {2, s_sag_rough ? 0.0f : (float)s_sag.drop_mv, (float)s_sag.load_ppm, (float)s_sag.vbat_mv,
                  (float)e.m.base_ma, (float)e.m.chain_ma, (float)e.var_base, (float)e.cov,
                  e.learned ? (float)e.var_chain : 0.0f,
                  CONFIG_LK_BATTERY_CAPACITY_MAH, CONFIG_LK_BOOST_EFFICIENCY_PCT};
    nvs_handle_t h;
    if (nvs_open(k_nvs_ns, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, k_nvs_learned, &v, sizeof(v));
        nvs_commit(h);
        nvs_close(h);
    }
}

static void load_learned()
{
    nvs_handle_t h;
    if (nvs_open(k_nvs_ns, NVS_READONLY, &h) == ESP_OK) {
        stored_t v = {};
        size_t len = sizeof(v);
        int32_t r = 0;
        if (nvs_get_blob(h, k_nvs_learned, &v, &len) == ESP_OK && len == sizeof(v) &&
            (v.version == 1 || v.version == 2)) {
            /* written this way, the conditions are also false for NaN */
            if (v.drop_mv > 0 && v.drop_mv < 2000 && v.drop_ppm > 0 && v.drop_ppm <= 1e6f && v.drop_vbat_mv > 2000 &&
                v.drop_vbat_mv < 5000) {
                s_sag.drop_mv = v.drop_mv;
                s_sag.load_ppm = (uint32_t)v.drop_ppm;
                s_sag.vbat_mv = v.drop_vbat_mv;
            }
            using E = battery_model::Estimate;
            if (v.version == 1) { /* the chain current stays true */
                v.base_ma = (float)E().m.base_ma;
                v.var_base = (float)E::k_var_base;
                v.cov = 0;
            }
            if (v.var_chain > 0 && v.var_chain < 1e12f && v.var_base > 0 && v.var_base < 1e4f &&
                v.cov * v.cov <= 1.01f * v.var_chain * v.var_base && v.base_ma >= E::k_base_min_ma &&
                v.base_ma <= E::k_base_max_ma && v.chain_ma >= E::k_chain_min_ma && v.chain_ma <= E::k_chain_max_ma &&
                v.capacity_mah > 0 && v.efficiency_pct > 0) {
                /* The currents were learned relative to the capacity and efficiency of that time */
                double kb = CONFIG_LK_BATTERY_CAPACITY_MAH / v.capacity_mah;
                double kc = kb * CONFIG_LK_BOOST_EFFICIENCY_PCT / v.efficiency_pct;
                s_estimate.m.base_ma = v.base_ma * kb;
                s_estimate.m.chain_ma = v.chain_ma * kc;
                s_estimate.var_base = v.var_base * kb * kb;
                s_estimate.cov = v.cov * kb * kc;
                s_estimate.var_chain = v.var_chain * kc * kc;
                s_estimate.learned = true;
            }
        } else if (nvs_get_i32(h, k_nvs_r_old, &r) == ESP_OK && r >= 10 && r <= 5000) {
            /* Before 0.4.1: only the resistance, always for a chain current of 200 mA */
            battery_model::Model old;
            old.chain_ma = 200;
            s_sag.load_ppm = CONFIG_LK_MAX_DUTY_PCT * 10000;
            s_sag.vbat_mv = 3800;
            s_sag.set_r(r, old);
        }
        nvs_close(h);
    }
    set_learned_r();
    ESP_LOGI(TAG, "Battery path resistance %" PRId32 " mOhm (%s), chain current %d +- %d mA (%s), base current %d mA",
             s_r_mohm, s_sag.drop_mv > 0 ? "learned" : "default", (int)s_estimate.m.chain_ma,
             (int)s_estimate.chain_err_ma(), s_estimate.learned ? "learned" : "default", (int)s_estimate.m.base_ma);
}

static double now_s()
{
    return esp_timer_get_time() / 1e6;
}

/* Called with the loaded Vbat when a load change has settled; learns R if a switch-on on battery preceded it */
static void learn_r(int vload_mv, bool usb)
{
    int rest = s_learn_rest_mv;
    if (rest == 0) {
        return;
    }
    s_learn_rest_mv = 0;
    uint32_t load = light_driver_load_ppm();
    if (usb || esp_timer_get_time() - s_learn_at_us > k_learn_window_us || load < k_learn_min_load_ppm) {
        return;
    }
    int drop = rest - vload_mv;
    int32_t i_ma = load_current_ma(vload_mv);
    int expected = s_r_mohm * i_ma / 1000;
    /* A small drop is only noise, unless a large one was expected: then the learned value is wrong */
    if ((drop < k_learn_min_drop_mv && expected < 2 * k_learn_min_drop_mv) || drop > k_learn_max_drop_mv || i_ma <= 0) {
        ESP_LOGI(TAG, "Sag learning skipped: drop %d mV, model current %" PRId32 " mA", drop, i_ma);
        return;
    }
    if (drop < 1) {
        drop = 1;
    }
    double r = drop * 1000.0 / i_ma;
    r = r < k_r_min_mohm ? k_r_min_mohm : r > k_r_max_mohm ? k_r_max_mohm : r;
    int32_t old = s_r_mohm;
    /* Average with the earlier value, or replace it if it does not fit at all (another strip or cell contact) */
    bool replace = s_sag.drop_mv <= 0 || s_sag_rough ||
                   ((r > old * 1.5 || r * 1.5 < old) && abs(drop - expected) > k_learn_min_drop_mv);
    bool first = s_sag.drop_mv <= 0 || s_sag_rough;
    s_sag.load_ppm = load;
    s_sag.vbat_mv = vload_mv;
    s_sag.set_r(replace ? r : (old + r) / 2, s_estimate.m);
    s_sag_fresh = true;
    s_sag_rough = false;
    set_learned_r();
    ESP_LOGI(TAG, "Sag: %d -> %d mV at %" PRId32 " mA = %d mOhm, now %" PRId32 " mOhm", rest, vload_mv, i_ma, (int)r,
             s_r_mohm);
    if (first || s_r_mohm * 20 < old * 19 || s_r_mohm * 20 > old * 21) { /* only changes > 5 % (flash wear) */
        store_learned();
    }
}

/* A new board that was only ever switched on brightly while on USB has no measured drop when USB is unplugged, and
 * the chain current is hardly known either. Take the last voltage with the chain off instead, until learn_r() can
 * measure. Every measurement passes here. */
static void estimate_sag(int vbat_mv, bool usb, bool charging)
{
    uint32_t load = light_driver_load_ppm();
    if (load == 0) {
        s_off_mv = vbat_mv - (usb && charging ? k_charge_lift_mv : 0);
        s_off_s = now_s();
    } else if (!usb && s_off_mv > 0) {
        int drop = s_off_mv - vbat_mv;
        if (s_sag.drop_mv <= 0 && load >= k_learn_min_load_ppm && now_s() - s_off_s < k_off_max_s &&
            drop >= k_learn_min_drop_mv && drop <= k_learn_max_drop_mv) {
            s_sag.load_ppm = load;
            s_sag.vbat_mv = vbat_mv;
            s_sag.drop_mv = drop;
            s_sag_rough = true;
            set_learned_r();
            ESP_LOGI(TAG, "Sag: about %d mV below the last voltage with the chain off, R %" PRId32 " mOhm", drop,
                     s_r_mohm);
        }
        s_off_mv = 0;
    }
}

/* Learns the chain current from the discharge, see battery_model.h. Every measurement passes here. */
static void learn_chain(int vbat_mv, bool usb)
{
    uint32_t load = light_driver_load_ppm();
    if (usb) {
        s_learner.stop(); /* the charger supplies part of the current: nothing to learn */
        return;
    }
    if (!s_learner.running()) {
        s_learner.start(now_s(), load, vbat_mv, s_estimate);
        return;
    }
    s_learner.account(now_s(), load);
    if (!s_learner.sample(now_s(), vbat_mv, s_estimate.m, s_r_mohm)) {
        return;
    }
    int old_chain = (int)s_estimate.m.chain_ma, old_base = (int)s_estimate.m.base_ma;
    int32_t old_r = s_r_mohm;
    s_estimate = s_learner.estimate();
    if (s_learner.other_strip() && !s_sag_fresh && s_sag.drop_mv > 0) {
        s_sag.set_r(old_r, s_estimate.m); /* the drop is from the other strip: the resistance is still right */
    }
    set_learned_r();
    ESP_LOGI(TAG, "Chain current learned over %d %% of the capacity%s: %d -> %d +- %d mA at 100 %% duty, "
             "base %d -> %d mA, R %" PRId32 " -> %" PRId32 " mOhm", (int)(s_learner.result_permille() / 10),
             s_learner.other_strip() ? " (other strip)" : "", old_chain, (int)s_estimate.m.chain_ma,
             (int)s_estimate.chain_err_ma(), old_base, (int)s_estimate.m.base_ma, old_r, s_r_mohm);
    store_learned();
}

/* Remaining runtime in s, coarsely rounded so that not every measurement triggers a report.
 * Lit: until the reserve is reached and the chain switches off. Off: until the cell is empty. */
static uint32_t estimate_runtime_s(uint8_t pct, int vbat_mv)
{
    if (light_driver_load_ppm() > 0) {
        pct = pct > CONFIG_LK_RESERVE_PCT ? pct - CONFIG_LK_RESERVE_PCT : 0;
    }
    uint64_t rem_uah = (uint64_t)CONFIG_LK_BATTERY_CAPACITY_MAH * 1000u * pct / 100u;
    uint32_t i_ua = estimate_current_ua(vbat_mv);
    uint64_t s = rem_uah * 3600u / (i_ua ? i_ua : 1);
    uint64_t step = s < 2 * 3600 ? 60 : (s < 2 * 86400 ? 600 : 3600);
    s = (s + step / 2) / step * step;
    return s > UINT32_MAX - 1 ? UINT32_MAX - 1 : (uint32_t)s;
}

/* BatVoltage has the quality "changes omitted": the spec forbids reporting changes to subscribers, a
 * controller reads the value when it wants it. attribute::update() would report every millivolt, so only
 * store it. ESP_ERR_NOT_FINISHED = value unchanged. */
static void store_voltage(int vbat_mv)
{
    esp_matter_attr_val_t v = esp_matter_nullable_uint32(nullable<uint32_t>((uint32_t)vbat_mv));
    esp_err_t err = attribute::set_val(
        attribute::get(s_endpoint, PowerSource::Id, PowerSource::Attributes::BatVoltage::Id), &v, false);
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) {
        ESP_LOGW(TAG, "Storing BatVoltage failed: %d", err);
    }
}

static void update_attr(uint32_t attr_id, esp_matter_attr_val_t v)
{
    esp_err_t err = attribute::update(s_endpoint, PowerSource::Id, attr_id, &v);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Updating attribute 0x%04" PRIx32 " failed: %d", attr_id, err);
    }
}

/* Is DONE_STAT wired to THERM? The charger feeds 50 uA into THERM, which gives 0.22..0.8 V across the NTC and
 * the internal pull-down (~45 kOhm). Without the wire the pull-down holds the pin near 0 V (D5 blocks).
 * Only while USB is present, and not while the pin is driven. */
static bool therm_wired()
{
    gpio_num_t pin = (gpio_num_t)CONFIG_LK_GPIO_DONE_STAT;
    int mv = read_mv(s_ch_done, s_cali_done, pin); /* leaves the pin analog, without pull-up */
    gpio_pulldown_dis(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    return mv > k_therm_min_mv;
}

static void set_charge_hold(bool hold)
{
    if (hold == s_charge_hold) {
        return;
    }
    gpio_num_t pin = (gpio_num_t)CONFIG_LK_GPIO_DONE_STAT;
    if (hold) {
        gpio_set_level(pin, 0);
        gpio_set_direction(pin, GPIO_MODE_OUTPUT_OD);
    } else {
        gpio_set_direction(pin, GPIO_MODE_INPUT);
    }
    s_charge_hold = hold;
    ESP_LOGI(TAG, "Charging %s", hold ? "paused (long time on USB)" : "released");
}

/* Pure decision, hysteresis in "hold". vrest is only exact while paused; vbat is what the charger raises.
 * The charge current lifts vbat by 0.05..0.25 V, depending on cell and holder: the minimum charging time keeps
 * the pauses hours apart when that alone already reaches the stop voltage. */
static bool hold_wanted(bool hold, int64_t on_usb_us, int64_t charging_us, int vbat, int vrest)
{
    if (CONFIG_LK_USB_HOLD_AFTER_H == 0 || on_usb_us < CONFIG_LK_USB_HOLD_AFTER_H * 3600LL * 1000000LL) {
        return false;
    }
    return hold ? vrest > CONFIG_LK_USB_HOLD_START_MV
                : vbat >= CONFIG_LK_USB_HOLD_STOP_MV && charging_us >= k_min_charge_us;
}

/* Pure decision, hysteresis in "blocked". fed = the charger supplies the cell: then only the voltage limits count */
static bool empty_wanted(bool blocked, bool fed, int vbat, uint8_t pct)
{
    if (vbat < CONFIG_LK_VBAT_CUTOFF_MV || (!fed && CONFIG_LK_RESERVE_PCT > 0 && pct <= CONFIG_LK_RESERVE_PCT)) {
        return true;
    }
    if (vbat > CONFIG_LK_VBAT_RESUME_MV && (fed || pct >= CONFIG_LK_RESERVE_RELEASE_PCT)) {
        return false;
    }
    return blocked;
}

/* MCP73833 status (STAT1/STAT2, open drain, low = active):
 *   L/Hi-Z charging (preconditioning, fast charge, constant voltage)   Hi-Z/L charge complete
 *   Hi-Z/Hi-Z standby, shutdown, temperature fault (NTC outside ~2..46 degC) or timer fault   L/L test mode */
static uint8_t charger_state(bool usb, int vbat)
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
    gpio_pullup_en((gpio_num_t)CONFIG_LK_GPIO_CHG_STAT);
    if (s_therm_wired) {
        gpio_pullup_dis((gpio_num_t)CONFIG_LK_GPIO_DONE_STAT); /* would shift the temperature window */
    } else {
        gpio_pullup_en((gpio_num_t)CONFIG_LK_GPIO_DONE_STAT);  /* therm_wired() switched it off */
    }
    s_pullups = true;
    esp_rom_delay_us(200); /* settle: internal pull-up ~45 kOhm against the diode/trace capacitance */
    bool charging = gpio_get_level((gpio_num_t)CONFIG_LK_GPIO_CHG_STAT) == 0;
    if (s_therm_wired) { /* STAT2 is not connected: full = not charging above the recharge threshold */
        if (charging && s_charge_hold) {
            ESP_LOGW(TAG, "Charger does not react to the pause: check the wire from D5 to TH1");
        }
        return charging ? kStateCharging
                        : (!s_charge_hold && vbat > k_recharge_mv ? kStateFull : kStateNotCharging);
    }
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

/* USB pads and the pull-up on D+ only while USB power is present, see header. Disabling the pads alone
 * leaves the pull-up on: it has its own switch. The ~2.5 V fed back through U6 stay below the 3 V detection
 * threshold, so unplugging is still noticed with the pull-up on. */
static bool s_usb_pads_on = true;

static void IRAM_ATTR usb_pads_apply()
{
    usb_serial_jtag_pull_override_vals_t pull = {};
    pull.dp_pu = s_usb_pads_on; /* also the reset value of the register, used again without the override */
    usb_serial_jtag_ll_phy_enable_pull_override(&pull);
    if (s_usb_pads_on) {
        usb_serial_jtag_ll_phy_disable_pull_override();
    }
    usb_serial_jtag_ll_phy_enable_pad(s_usb_pads_on);
}

static void usb_pads(bool usb)
{
    if (usb != s_usb_pads_on) {
        s_usb_pads_on = usb;
        usb_pads_apply();
    }
}

/* Light sleep powers the USB controller down, which resets its registers: after every wake-up the pull-up on D+ is on
 * again and feeds VBUS, and ESP-IDF switches only the pads off, about 1 ms later. Many wake-ups per second would keep
 * VBUS too high for a USB-C port (see header). So this runs as soon as the CPU does, before ESP-IDF restores anything:
 * the flash is still off, everything used here must be in RAM. */
static uint32_t s_sleeps = 0, s_sleeps_off = 0; /* light sleeps on battery, those without peripheral power */
static int s_vbus_max_mv = 0;                   /* highest VBUS on battery */

static esp_err_t IRAM_ATTR usb_pads_on_wake(void *, void *)
{
    if (!s_usb_pads_on) {
        s_sleeps++;
        s_sleeps_off += !USB_SERIAL_JTAG.conf0.pad_pull_override; /* lost only with the power */
        usb_pads_apply();
    }
    return ESP_OK;
}

/* A sleep without peripheral power leaves ESP-IDF's automatic register backup switched off (6.0.3,
 * sleep_retention_do_system_retention). If a driver then keeps only the peripherals powered in a later sleep, the radio
 * loses its registers and the chip crashes (0.4.9). ESP-IDF switches the backup off again where it must be. */
static esp_err_t IRAM_ATTR backup_after_sleep(int64_t, void *)
{
    pmu_sleep_enable_regdma_backup();
    return ESP_OK;
}

static void note_vbus(int vbus_mv, bool usb)
{
    static double s_usb_s = 0;
    if (usb) {
        s_usb_s = now_s();
    } else if (now_s() - s_usb_s > 60 && vbus_mv > s_vbus_max_mv) { /* C1 has discharged after unplugging */
        s_vbus_max_mv = vbus_mv;
    }
}

/* Keep the chip awake while USB power is present (see header). After plugging in it takes up to
 * LK_USB_CHECK_INTERVAL_S and one radio poll until the log and esptool work. */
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

/* Announce the board to the computer after a pause without pull-up, which looks like plugging in. Until the firmware
 * has noticed USB, the computer may see the short pull-up of every wake-up, get no answer and give up (macOS after 8
 * tries). Once 0.4.12 stayed invisible like that until it was plugged in again. */
static void usb_connect()
{
    usb_pads(false);
    esp_timer_stop(s_usb_connect_timer);
    esp_timer_start_once(s_usb_connect_timer, 1000000);
}

/* Runs in the Matter thread */
static void usb_connect_work(intptr_t)
{
    if (s_last_usb) {
        s_usb_frame = USB_SERIAL_JTAG.fram_num.sof_frame_index;
        usb_pads(true);
    }
}

static void usb_connect_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(usb_connect_work, 0));
}

/* At every USB check after plugging in: connect again while no computer has sent a USB frame. Only at every second
 * check, the Mac took up to 3.6 s to react. A charger never does, so not for ever. Not usb_serial_jtag_is_connected():
 * it can turn false on a working connection (a few missed frames, macOS suspending the idle port) and would cut it. */
static void check_usb_connection()
{
    if (!s_last_usb || s_usb_checks == 0 || !s_usb_pads_on) {
        return;
    }
    if (USB_SERIAL_JTAG.fram_num.sof_frame_index != s_usb_frame) {
        s_usb_checks = 0;
    } else if (--s_usb_checks % 2 == 0 && s_usb_checks > 0) {
        usb_connect();
    }
}

/* Loaded Vbat without the cap, from the present one */
static double uncapped_mv(uint32_t load_ppm, int vbat_mv)
{
    uint32_t full = (uint32_t)((uint64_t)load_ppm * 100 / CONFIG_LK_LOWBAT_MAX_PCT);
    full = full < CONFIG_LK_MAX_DUTY_PCT * 10000 ? full : CONFIG_LK_MAX_DUTY_PCT * 10000;
    const battery_model::Model &m = s_estimate.m;
    return vbat_mv - s_r_mohm * (m.battery_ma(full, CONFIG_LK_VBAT_CUTOFF_MV) - m.battery_ma(load_ppm, vbat_mv)) / 1000;
}

static void cap_brightness(bool cap)
{
    if (cap && !s_capped) {
        s_capped_s = now_s();
    }
    s_capped = cap;
    light_driver_set_cap(cap ? CONFIG_LK_LOWBAT_MAX_PCT : 100);
}

/* Runs in the Matter thread */
static void measure_and_publish(intptr_t after_load_change)
{
    int vbus = read_mv(s_ch_vbus, s_cali_vbus) * 2;
    bool usb = vbus > 3000;
    note_vbus(vbus, usb);
    if (usb == s_last_usb && now_s() - s_measured_s < k_max_skip_s &&
        (now_s() < s_settled_s || light_driver_is_identifying())) {
        return; /* the load timer follows */
    }
    s_measured_s = now_s();
    int vbat = read_mv(s_ch_vbat, s_cali_vbat) * 2;
    s_last_usb = usb;
    bool plugged_in = usb && !s_usb_awake;
    keep_awake_on_usb(usb);
    if (!usb) {
        usb_pads(false);
    } else if (plugged_in) {
        s_usb_checks = k_usb_checks;
        usb_connect();
    }
    if (!s_learner.running()) {
        s_sag_fresh = false; /* a new discharge begins, possibly with learn_r() */
    }
    if (after_load_change) {
        learn_r(vbat, usb);
    }
    estimate_sag(vbat, usb, s_charging);
    learn_chain(vbat, usb);
    bool fed = usb && !s_charge_hold; /* the charger supplies the cell or the chain */

    /* Sag correction (see header): vrest = Vbat as it would read with the chain off */
    uint32_t load = light_driver_load_ppm();
    int vrest = vbat;
    if (load > 0 && !fed) {
        vrest = (int)s_estimate.m.rest_mv(load, vbat, s_r_mohm);
    }
    uint8_t pct;
    if (load == 0) {
        pct = mv_to_percent(vbat);
        s_rest_pct = pct;
    } else if (!fed) {
        pct = mv_to_percent(vrest);
    } else {
        pct = s_rest_pct >= 0 ? (uint8_t)s_rest_pct : mv_to_percent(vbat);
    }

    /* Weak battery: cap the brightness (reduces the load, extends the runtime).
     * Uses the corrected voltage, and the loaded one shortly before the cut-off. */
    bool dimmed = s_capped && now_s() - s_capped_s >= CONFIG_LK_LOWBAT_CAP_FADE_MS / 1000.0;
    if (vrest < CONFIG_LK_VBAT_WARN_MV || (load > 0 && vbat < CONFIG_LK_VBAT_CUTOFF_MV + k_cap_raw_extra_mv)) {
        cap_brightness(true);
    } else if (load == 0 ? vrest > CONFIG_LK_VBAT_WARN_RELEASE_MV
                         : vrest > CONFIG_LK_VBAT_WARN_RELEASE_MV + k_cap_lit_extra_mv &&
                           now_s() - s_capped_s > k_cap_min_s &&
                           uncapped_mv(load, vbat) > CONFIG_LK_VBAT_CUTOFF_MV + k_cap_full_extra_mv) {
        cap_brightness(false);
    }

    /* Reserve and deep-discharge protection with hysteresis (the S-8261 only disconnects at 2.50 V).
     * The chain fades out slowly (light_driver_set_inhibit) instead of switching off hard. */
    bool blocked = light_driver_is_inhibited();
    bool empty = empty_wanted(blocked, fed, vbat, pct);
    if (empty && !blocked && load > 0 && !dimmed && vbat >= k_lit_min_mv) {
        /* A strong strip can pull a half full cell below the cut-off: dim first (above, or now) and measure again when
         * the fade is over. */
        cap_brightness(true);
        empty = false;
    }
    if (empty != blocked) {
        light_driver_set_inhibit(empty);
        if (empty) {
            esp_matter_attr_val_t off = esp_matter_bool(false);
            attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &off);
        }
    }
    /* Blocked at startup (battery_init): the restored OnOff may still say "on" */
    if (s_sync_off && light_driver_is_inhibited()) {
        esp_matter_attr_val_t off = esp_matter_bool(false);
        attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &off);
    }
    s_sync_off = false;

    uint8_t level = kChargeOk;
    if (empty) {
        level = kChargeCritical;
    } else if (vrest < CONFIG_LK_VBAT_WARN_MV) {
        level = kChargeWarning;
    }

    /* Charge hold: decide for the next interval, then read the charger */
    if (!usb) {
        s_usb_since_us = 0;
        s_therm_wired = false;
        set_charge_hold(false);
    } else {
        int64_t now = esp_timer_get_time();
        if (s_usb_since_us == 0) {
            s_usb_since_us = now;
            s_charge_since_us = now;
        }
        if (!s_therm_wired && therm_wired()) {
            s_therm_wired = true;
            ESP_LOGI(TAG, "Charge hold available (DONE_STAT wired to THERM)");
        }
        if (s_charge_hold) {
            s_charge_since_us = now;
        }
        set_charge_hold(s_therm_wired &&
                        hold_wanted(s_charge_hold, now - s_usb_since_us, now - s_charge_since_us, vbat, vrest));
    }
    uint8_t state = charger_state(usb, vbat);
    s_charging = state == kStateCharging;

    nullable<uint32_t> runtime;
    if (!usb) {
        runtime = nullable<uint32_t>(estimate_runtime_s(pct, vbat));
    }

    ESP_LOGI(TAG, "Vbat=%d mV (rest %d mV, %u%%) Vbus=%d mV usb=%d charge_state=%u%s level=%u load=%" PRIu32
             " permille R=%" PRId32 " mOhm chain=%d mA%s remaining=%" PRIu32 " min", vbat, vrest, pct, vbus, usb, state,
             s_charge_hold ? " (paused)" : "", level, load / 1000, s_r_mohm, (int)s_estimate.m.chain_ma,
             s_estimate.learned ? "" : " (default)", runtime.is_null() ? 0 : runtime.value() / 60);
    if (usb && s_sleeps > 0) {
        ESP_LOGI(TAG, "On battery since the start: peripherals without power in %" PRIu32 " of %" PRIu32
                 " light sleeps, Vbus up to %d mV", s_sleeps_off, s_sleeps, s_vbus_max_mv);
    }

    store_voltage(vbat);
    /* BatPercentRemaining is in half percent (0..200) */
    update_attr(PowerSource::Attributes::BatPercentRemaining::Id,
                esp_matter_nullable_uint8(nullable<uint8_t>((uint8_t)(pct * 2))));
    update_attr(PowerSource::Attributes::BatChargeLevel::Id, esp_matter_enum8(level));
    update_attr(PowerSource::Attributes::BatChargeState::Id, esp_matter_enum8(state));
    update_attr(PowerSource::Attributes::BatTimeRemaining::Id, esp_matter_nullable_uint32(runtime));
}

static void timer_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(measure_and_publish, 0));
}

static void load_timer_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(measure_and_publish, 1));
}

/* Runs in the Matter thread: full measurement only when the USB state changed */
static void usb_check_work(intptr_t)
{
    int vbus = read_mv(s_ch_vbus, s_cali_vbus) * 2;
    bool usb = vbus > 3000;
    note_vbus(vbus, usb);
    if (usb != s_last_usb) {
        ESP_LOGI(TAG, "USB %s", usb ? "plugged in" : "unplugged");
        measure_and_publish(0);
    } else {
        check_usb_connection();
    }
}

static void usb_check_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(usb_check_work, 0));
}

void battery_notify_switch_on()
{
    if (!s_ready) {
        return;
    }
    s_learn_rest_mv = 0;
    if (read_mv(s_ch_vbus, s_cali_vbus) * 2 > 3000) {
        return; /* on USB the charger carries part of the load: nothing to learn */
    }
    s_learn_rest_mv = read_mv(s_ch_vbat, s_cali_vbat) * 2;
    s_learn_at_us = esp_timer_get_time();
}

void battery_notify_load_change(uint32_t fade_ms)
{
    s_learner.account(now_s(), light_driver_load_ppm());
    /* Matter transitions produce many steps: recompute only 2 s after the last fade.
     * By then the voltage has also settled under the new load. */
    uint32_t wait_ms = fade_ms + k_load_debounce_ms;
    s_settled_s = now_s() + wait_ms / 1000.0;
    if (s_load_timer) {
        esp_timer_stop(s_load_timer);
        esp_timer_start_once(s_load_timer, wait_ms * 1000ULL);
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
    s_cali_vbat = make_cali(s_ch_vbat);
    s_cali_vbus = make_cali(s_ch_vbus);
    /* DONE_STAT is a digital input that therm_wired() also measures */
    adc_unit_t u3;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(CONFIG_LK_GPIO_DONE_STAT, &u3, &s_ch_done));
    if (u3 != ADC_UNIT_1) {
        ESP_LOGE(TAG, "DONE_STAT must be on ADC1");
        return ESP_ERR_INVALID_ARG;
    }
    s_cali_done = make_cali(s_ch_done);
    s_ready = true;
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "usb_power", &s_usb_pm_lock));
    esp_pm_sleep_cbs_register_config_t sleep_cbs = {};
    sleep_cbs.exit_cb = backup_after_sleep;
    ESP_ERROR_CHECK(esp_pm_light_sleep_register_cbs(&sleep_cbs));
    esp_sleep_event_cb_config_t wake_cb = {};
    wake_cb.cb = usb_pads_on_wake;
    ESP_ERROR_CHECK(esp_sleep_register_event_callback(SLEEP_EVENT_HW_EXIT_SLEEP, &wake_cb));
    bool usb = read_mv(s_ch_vbus, s_cali_vbus) * 2 > 3000;
    s_usb_pads_on = usb;
    usb_pads_apply(); /* always: a software reset may keep the registers of the previous run */
    keep_awake_on_usb(usb);

    /* Check the battery before the light state is restored: the chain is still off, so this is the
     * unloaded voltage. A nearly empty cell must not be loaded with the restored "on" (USB or not). */
    load_learned();
    int vbat = read_mv(s_ch_vbat, s_cali_vbat) * 2;
    s_rest_pct = mv_to_percent(vbat);
    if (empty_wanted(false, usb, vbat, (uint8_t)s_rest_pct)) {
        ESP_LOGW(TAG, "Vbat=%d mV (%d%%) at startup: chain blocked until %d mV and %d%% or USB", vbat, s_rest_pct,
                 CONFIG_LK_VBAT_RESUME_MV, CONFIG_LK_RESERVE_RELEASE_PCT);
        light_driver_set_inhibit(true);
        s_sync_off = true;
    } else if (vbat < CONFIG_LK_VBAT_WARN_MV) {
        cap_brightness(true);
    }
    return ESP_OK;
}

esp_err_t battery_start(uint16_t endpoint_id)
{
    s_endpoint = endpoint_id;
    /* Matter is running already: no command may change the load (and start s_load_timer) in between */
    lock::ScopedChipStackLock lock(portMAX_DELAY);
    esp_timer_create_args_t args = {};
    args.callback = timer_cb;
    args.name = "battery";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_timer, (uint64_t)CONFIG_LK_BATTERY_INTERVAL_S * 1000000ULL));
    args.name = "battery_load";
    args.callback = load_timer_cb;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_load_timer));
    args.name = "usb_connect";
    args.callback = usb_connect_cb;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_usb_connect_timer));
    args.name = "battery_usb";
    args.callback = usb_check_cb;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_usb_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_usb_timer, (uint64_t)CONFIG_LK_USB_CHECK_INTERVAL_S * 1000000ULL));

    /* First measurement right away, or when the restored light has faded in (the load timer did not exist yet) */
    double wait_s = s_settled_s - now_s();
    if (wait_s > 0) {
        ESP_ERROR_CHECK(esp_timer_start_once(s_load_timer, (uint64_t)(wait_s * 1e6)));
    } else {
        LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(measure_and_publish, 0));
    }
    return ESP_OK;
}
