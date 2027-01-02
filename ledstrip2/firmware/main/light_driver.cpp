/*
 * LED strip output stage of version 2:
 *   TPS63802 buck-boost (LED_EN) -> VLED -> H-bridge DRV8837 (HB_A, HB_B) -> strip -> RS2 25 mOhm -> GND
 *   MCP4725 DAC into the converter's feedback node, INA190A2 (x50) on RS2 -> LED_ISENSE (1.25 V/A)
 *
 *   VLED = 4.99 V - V(DAC) - 0.383 x V(ISENSE)       (R8 180k, R9 23k7, R22 180k, R23 470k, VFB 0.5 V)
 *
 * The converter regulates a voltage; this file closes the current loop in software: every 20 ms the
 * strip task measures the average strip current and trims the DAC until the current matches the
 * brightness. Brightness -> current: I = Imax x (level / 254)^2. Above LK_STRIP_MIN_REG_PCT of Imax
 * the current is steady; below, it stays at that value and the H-bridge chops it.
 *
 * No audible noise: nothing switches the strip current between 20 Hz and 20 kHz. Chopping and the
 * alternation of anti-parallel strips run at LK_STRIP_PWM_HZ (23.4 kHz), and LED_EN also holds the
 * converter in forced PWM (its power save mode would burst at audible rates below about 20 mA).
 *
 * Imax, the current at full brightness, is not known for a strip bought in a shop: the original battery
 * box or plug sets it with a resistor, between about 40 and 250 mA for battery strings and more for long
 * USB strings, whatever the number of LEDs. It starts at LK_STRIP_MAX_MA (low, safe for a short string),
 * is set by eye with the +/- buttons (button.cpp), kept in NVS and never exceeds LK_STRIP_LIMIT_MA.
 *
 * H-bridge: HB_A high = current OUT_A -> OUT_B, HB_B high = the other way, both low = off. LED_EN supplies
 * the bridge chip. It has its own dead time and cuts off above 1.9..3.5 A within about 1 us, trying again
 * every 1 ms; a short can therefore show up as a few mA on average instead of a large current.
 * At every switch-on from off the polarity test first looks for a short at the lowest voltage (1.8 V, below
 * the forward voltage of the LEDs), then raises the voltage in small steps and drives both directions:
 *   one direction conducts  -> ordinary strip, the bridge uses that direction (polarity protection)
 *   both conduct            -> anti-parallel strip: the directions alternate at LK_STRIP_PWM_HZ,
 *                              the share of direction A is the "mix" (mode button or colour temperature)
 *   none / too much current -> nothing connected / short circuit: the strip stays off
 * For an anti-parallel strip Imax is the current of one direction while it is on.
 * If the current collapses while lit although the voltage is at its limit (strip unplugged or shorted), the
 * test runs again.
 *
 * Threads: the public functions run in the Matter thread and only set the target (brightness, fade
 * time, mix). The strip task owns the hardware (DAC, ADC, LEDC, LED_EN) and does the fades.
 *
 * Light sleep while lit: during a fade and until the current has settled a PM lock keeps the chip awake and the
 * task looks at the strip every 20 ms. After that nothing needs the CPU: the task looks every 250 ms and the chip
 * sleeps in between, see rest(). From 10 % brightness an ordinary strip gets a steady current, so the pins of the
 * bridge are simply held; chopped or anti-parallel strips need the PWM in sleep, i.e. the crystal and the
 * peripheral domain stay on. With the converter off the DAC is in power-down.
 *
 * NOT TESTED ON HARDWARE: loop gain, thresholds and timings are first estimates for bring-up.
 */
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_private/esp_sleep_internal.h>
#include <esp_rom_sys.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>
#include <cstdlib>
#include <inttypes.h>
#include <nvs.h>

#include <esp_matter.h>
#include <platform/PlatformManager.h>
#include <app_priv.h>

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "light";

/* ---------------------------------------------------------------- constants */

static constexpr ledc_mode_t k_mode = LEDC_LOW_SPEED_MODE;
static constexpr ledc_timer_t k_timer = LEDC_TIMER_0;
static constexpr ledc_channel_t k_ch_a = LEDC_CHANNEL_0, k_ch_b = LEDC_CHANNEL_1;
/* 23.4 kHz from the 32 MHz crystal, the only fast clock that can stay on in light sleep: at most 10 bit */
static constexpr ledc_timer_bit_t k_res = LEDC_TIMER_10_BIT;
static constexpr uint32_t k_period = 1u << k_res; /* LEDC counts per period */
static constexpr uint32_t ns_to_counts(uint32_t ns)
{
    return (uint32_t)(((uint64_t)ns * CONFIG_LK_STRIP_PWM_HZ * k_period + 999999999ULL) / 1000000000ULL);
}
static constexpr uint32_t k_min_on = ns_to_counts(CONFIG_LK_STRIP_MIN_PULSE_NS); /* shortest on-time */
static constexpr uint32_t k_gap = ns_to_counts(500); /* both off between the directions (DRV8837: 300 ns to switch off) */
static constexpr uint32_t k_duty_full = 10000;   /* scale of the on-time, 1/100 % */

static constexpr uint32_t k_b_max = 65535;       /* brightness scale: share of Imax */
static constexpr int k_tick_ms = 20;             /* regulation period */
static constexpr int k_settle_ms = 5;            /* from a new setting to the measurement: 5 x R24 x C26 */
static constexpr int k_rest_ms = 250;            /* ... and between the looks at the strip once it has settled */
static constexpr int k_rest_after = 25;          /* settled: 0.5 s in a row ... */
static constexpr int k_steady_mv = 2;            /* ... without a larger step of the setting */
static constexpr int k_wake_mv = 5;              /* a larger step ends the rest */
static constexpr int k_vref_mv = 4990;           /* VLED with DAC = 0 V and no current */
static constexpr int k_dac_max_mv = 3300;        /* DAC reference = 3V3 */
static constexpr int k_vset_min_mv = 1800;       /* lowest setting: TPS63802 output range 1.8..5.2 V (the DAC
                                                  * would reach 1.69 V) */
static constexpr int k_droop_mohm = 479;         /* analogue current feedback: VLED drops 0.479 V per A */
/* Integrator gain in mV per mA of error and tick: 0.4 x the lowest resistance the loop can see at a current,
 * i.e. droop, bridge and tracks (0.87 Ohm) plus the slope of the LEDs (about 40 mV / I). */
static inline int gain_mohm(int ma) { return 350 + 16000 / (ma > 1 ? ma : 1); }
static constexpr int k_step_max_mv = 100;        /* slew limit per tick */
static constexpr int k_isense_uv_per_ma = 1250;  /* 25 mOhm x 50 */
static constexpr int k_vled_div_num = 1470, k_vled_div_den = 470; /* R14 1M, R15 470k */

static constexpr int k_ilimit_ma = CONFIG_LK_STRIP_LIMIT_MA; /* what the board may deliver */
static constexpr int k_imax_floor_ma = 10;       /* lowest Imax the buttons can set */
static constexpr int k_probe_short_ma = 300;     /* at the lowest voltage: more than this ... */
static constexpr int k_probe_short_mv = 1000;    /* ... with less than this left at the output is a short */
static constexpr int k_probe_trip_ma = 50;       /* a short that trips the bridge's cut-off averages less (3.5 A
                                                  * for 1.3 us every 1 ms: 5 mA; 13 A at 5 V: 17 mA) */
static constexpr int k_probe_knee_mv = 1000;     /* no LED starts to conduct below this */
static constexpr int k_lost_ticks = 25;          /* 0.5 s without the expected current: strip gone */
static constexpr int k_probe_step_mv = 250;
static constexpr const char *k_nvs_ns = "strip", *k_nvs_imax = "imax";

/* Imax and what follows from it. Written by the Matter thread (buttons), read by the strip task. */
static std::atomic<int> s_imax_ma{CONFIG_LK_STRIP_MAX_MA < CONFIG_LK_STRIP_LIMIT_MA ? CONFIG_LK_STRIP_MAX_MA
                                                                                    : CONFIG_LK_STRIP_LIMIT_MA};
static int s_imax_saved_ma = 0;

static inline int imax_ma() { return s_imax_ma.load(); }
/* lowest steady current: the configured share of Imax, but enough to measure and regulate on (12 mA) */
static inline int ireg_min_ma(int imax)
{
    int ma = (imax * CONFIG_LK_STRIP_MIN_REG_PCT + 99) / 100;
    ma = ma < 12 ? 12 : ma;
    return ma > imax ? imax : ma;
}
/* "conducts", and the smallest average the loop regulates on */
static inline int i_conduct_ma(int imax) { return imax * 3 / 100 > 8 ? imax * 3 / 100 : 8; }
static inline int i_short_ma(int imax) { return imax * 3 / 2 + 50; }
/* ADC range for LED_ISENSE: the most sensitive one that still covers the overcurrent level of this Imax. The error
 * is +-7 mV in the lowest range and +-23 mV in the highest (ESP32-H2 datasheet), against 15 mV at 12 mA. A larger
 * current reads as the end of the range, which is still "too much". */
static inline adc_atten_t isense_atten(int imax)
{
    const int span_mv = i_short_ma(imax) * k_isense_uv_per_ma / 1000;
    return span_mv < 850 ? ADC_ATTEN_DB_0 : span_mv < 1150 ? ADC_ATTEN_DB_2_5 : span_mv < 1650 ? ADC_ATTEN_DB_6
                                                                                               : ADC_ATTEN_DB_12;
}

/* ---------------------------------------------------------------- target (Matter thread -> task) */

static std::atomic<uint32_t> s_cmd_target{0};    /* 0..k_b_max */
static std::atomic<uint32_t> s_cmd_fade_ms{0};
static std::atomic<uint32_t> s_cmd_gen{0};
static std::atomic<uint16_t> s_cmd_mix{500};     /* share of direction A, per mille */
static TaskHandle_t s_task = nullptr;

/* status (task -> others) */
static std::atomic<int> s_vled_mv{0}, s_strip_ma{0};
static std::atomic<int> s_kind{STRIP_UNKNOWN};

/* ---------------------------------------------------------------- state of the Matter thread */

static bool s_want_on = false;      /* from Matter */
static uint8_t s_level = 254;       /* Matter level 1..254 */
static std::atomic<bool> s_inhibit{false};
static uint8_t s_cap_pct = 100;     /* brightness cap (weak battery) */
static bool s_adjusting = false;    /* Imax is being set with the buttons: show full brightness */
static bool s_lit = false;          /* a target > 0 is set */
static uint16_t s_endpoint = 0;

/* Identify */
static bool s_id_active = false;
static bool s_id_phase_on = false;
static int s_id_steps = 0;          /* remaining half periods, <0 = until STOP */
static uint32_t s_id_period_ms = 0;
static uint32_t s_id_fade_ms = 0;
static esp_timer_handle_t s_id_timer = nullptr;

#if CONFIG_PM_ENABLE
static esp_pm_lock_handle_t s_pm_lock = nullptr;
#endif
static std::atomic<bool> s_hold_pins{false}; /* rest() -> sleep callbacks: hold the bridge pins in light sleep */

/* ---------------------------------------------------------------- hardware (strip task only) */

static SemaphoreHandle_t s_adc_lock = nullptr;
static adc_channel_t s_ch_i, s_ch_v;
static constexpr adc_atten_t k_attens[] = {ADC_ATTEN_DB_0, ADC_ATTEN_DB_2_5, ADC_ATTEN_DB_6, ADC_ATTEN_DB_12};
static constexpr int k_attens_n = sizeof(k_attens) / sizeof(k_attens[0]);
static adc_cali_handle_t s_cali_i[k_attens_n] = {}, s_cali_v = nullptr; /* s_cali_i, s_zero_uv: index = range */
static adc_atten_t s_atten_i = ADC_ATTEN_DB_12; /* range of LED_ISENSE, see isense_atten() */
static int s_zero_uv[k_attens_n] = {}; /* LED_ISENSE with the bridge off */
static int s_vset_mv = 0;           /* current converter setting (VLED without load) */
static int s_vset_frac_uv = 0;      /* rest of the last trim_vset() below 1 mV */
static int s_v_at_min_mv = 0;       /* setting that gives the lowest regulated current, 0 = unknown */
static int s_v_at_min_imax = 0;     /* ... and the Imax it was found for */
static int s_v_knee_mv = 0;         /* setting at which the polarity test saw the strip conduct */
static uint16_t s_dac_code = 0xFFFF;

static adc_cali_handle_t make_cali(adc_channel_t ch, adc_atten_t atten)
{ /* also used by usbc.cpp through light_driver_adc_cali() */
    adc_cali_handle_t h = nullptr;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cc = {};
    cc.unit_id = ADC_UNIT_1;
    cc.chan = ch;
    cc.atten = atten;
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

adc_cali_handle_t light_driver_adc_cali(adc_channel_t ch, adc_atten_t atten)
{
    return make_cali(ch, atten);
}

/* Average of several conversions in uV, 0 if the ADC fails. The unit exists only during the measurement: as long
 * as there is one, ESP-IDF keeps the peripheral and the radio domain powered in every light sleep (85 instead of
 * 25 uA, ESP32-H2 datasheet), with the strip off as well. The strip task and the battery task (CC lines) both
 * measure: the lock makes them wait for each other. */
static int adc_uv(adc_channel_t ch, adc_atten_t atten, adc_cali_handle_t cali, int samples)
{
    adc_oneshot_unit_handle_t unit = nullptr;
    adc_oneshot_unit_init_cfg_t ucfg = {};
    ucfg.unit_id = ADC_UNIT_1;
    adc_oneshot_chan_cfg_t ccfg = {};
    ccfg.bitwidth = ADC_BITWIDTH_DEFAULT;
    ccfg.atten = atten;
    int acc = 0, raw = 0;
    xSemaphoreTake(s_adc_lock, portMAX_DELAY);
    esp_err_t err = adc_oneshot_new_unit(&ucfg, &unit);
    if (err == ESP_OK) {
        err = adc_oneshot_config_channel(unit, ch, &ccfg);
        if (err == ESP_OK) {
            err = adc_oneshot_read(unit, ch, &raw); /* first conversion after power-on: not used */
        }
        for (int i = 0; i < samples && err == ESP_OK; i++) {
            esp_rom_delay_us(30);
            err = adc_oneshot_read(unit, ch, &raw);
            int mv = 0;
            if (!cali || adc_cali_raw_to_voltage(cali, raw, &mv) != ESP_OK) {
                mv = raw * 3300 / 4095; /* rough approximation without calibration, 12 dB range only */
            }
            acc += mv;
        }
        adc_oneshot_del_unit(unit);
    }
    xSemaphoreGive(s_adc_lock);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC channel %d: %s", ch, esp_err_to_name(err));
        return 0;
    }
    return acc * 1000 / samples;
}

int light_driver_adc_mv(adc_channel_t ch, adc_atten_t atten, adc_cali_handle_t cali)
{
    return adc_uv(ch, atten, cali, 1) / 1000;
}

/* Range of LED_ISENSE for the following measurements */
static void isense_set_atten(adc_atten_t atten)
{
    s_atten_i = s_cali_i[atten] ? atten : ADC_ATTEN_DB_12; /* the rough conversion in adc_uv() is meant for 12 dB */
}

/* LED_ISENSE in uV. R24/C26 (1 ms) already average the 23 kHz switching down to less than 1 % ripple; several
 * samples only reduce the noise of the ADC. After a change of the setting wait k_settle_ms first. */
static int isense_uv(int n = 8)
{
    return adc_uv(s_ch_i, s_atten_i, s_cali_i[s_atten_i], n);
}

static int strip_ua(int samples = 8)
{
    int uv = isense_uv(samples) - s_zero_uv[s_atten_i];
    return uv <= 0 ? 0 : uv * 100 / (k_isense_uv_per_ma / 10);
}

static int vled_mv()
{
    return adc_uv(s_ch_v, ADC_ATTEN_DB_12, s_cali_v, 4) / 1000 * k_vled_div_num / k_vled_div_den;
}

/* MCP4725 fast write: 0 0 PD1 PD0 D11..D8, D7..D0 */
static esp_err_t dac_write(uint16_t code)
{
    if (code > 4095) {
        code = 4095;
    }
    if (code == s_dac_code) {
        return ESP_OK;
    }
    const uint8_t b[2] = {(uint8_t)(code >> 8), (uint8_t)(code & 0xFF)};
    esp_err_t err = i2c_write(I2C_DEV_DAC, b, sizeof(b));
    if (err == ESP_OK) {
        s_dac_code = code;
    }
    return err;
}

static void dac_power_down()
{
    const uint8_t b[2] = {0x30, 0x00}; /* PD = 11: output 500k to GND, 60 nA */
    i2c_write(I2C_DEV_DAC, b, sizeof(b));
    s_dac_code = 0xFFFF;
}

/* The DAC starts with the contents of its EEPROM, from the factory half scale and switched on (about 0.2 mA
 * until the firmware runs). Written once per board: power-down. */
static void dac_store_power_down()
{
    uint8_t r[5] = {}; /* status + register (3 bytes), then the EEPROM: x PD1 PD0 x D11..D8, D7..D0 */
    if (i2c_read_raw(I2C_DEV_DAC, r, sizeof(r)) != ESP_OK || ((r[3] >> 5) & 3) == 3) {
        return;
    }
    const uint8_t b[3] = {0x66, 0x00, 0x00}; /* write register and EEPROM, PD = 11, code 0 */
    esp_err_t err = i2c_write(I2C_DEV_DAC, b, sizeof(b));
    vTaskDelay(pdMS_TO_TICKS(60)); /* 50 ms max.; until then the chip ignores writes */
    ESP_LOGI(TAG, "DAC set to start in power-down: %s", esp_err_to_name(err));
}

/* Sets the converter's no-load output voltage */
static esp_err_t set_vset(int mv)
{
    if (mv < k_vset_min_mv) {
        mv = k_vset_min_mv;
    } else if (mv > k_vref_mv) {
        mv = k_vref_mv;
    }
    s_vset_mv = mv;
    return dac_write((uint16_t)((k_vref_mv - mv) * 4095 / k_dac_max_mv));
}

/* One step of the current regulation: err_ua = missing current while the strip is on, at about ma */
static int trim_step_uv(int err_ua, int ma)
{
    int64_t uv = (int64_t)err_ua * gain_mohm(ma) / 1000;
    const int max = k_step_max_mv * 1000;
    return uv > max ? max : uv < -max ? -max : (int)uv;
}

static void trim_vset(int step_uv, int vmax_mv)
{
    int uv = s_vset_frac_uv + step_uv;
    int mv = s_vset_mv + uv / 1000;
    s_vset_frac_uv = uv % 1000;
    set_vset(mv > vmax_mv ? vmax_mv : mv);
}

static bool s_chopping = false; /* at least one bridge input switches; otherwise both are constant */

static void bridge_set(uint32_t on_a, uint32_t hp_a, uint32_t on_b, uint32_t hp_b)
{
    s_chopping = (on_a > 0 && on_a < k_period) || (on_b > 0 && on_b < k_period);
    ledc_set_duty_with_hpoint(k_mode, k_ch_a, on_a, hp_a);
    ledc_update_duty(k_mode, k_ch_a);
    ledc_set_duty_with_hpoint(k_mode, k_ch_b, on_b, hp_b);
    ledc_update_duty(k_mode, k_ch_b);
}

static void bridge_off()
{
    bridge_set(0, 0, 0, 0);
}

/* On-time in counts for a window: from the shortest pulse the bridge passes on up to the whole window */
static uint32_t on_counts(uint32_t window, uint32_t duty)
{
    return duty ? k_min_on + (window - k_min_on) * duty / k_duty_full : 0;
}

/* dirs: STRIP_DIR_A, STRIP_DIR_B or STRIP_ANTIPARALLEL; duty 0..k_duty_full = on-time within each
 * direction's window; mix = share of direction A (anti-parallel only). */
static void bridge_drive(int dirs, uint32_t duty, uint32_t mix_a)
{
    if (dirs == STRIP_ANTIPARALLEL && mix_a >= 1000) {
        dirs = STRIP_DIR_A;
    } else if (dirs == STRIP_ANTIPARALLEL && mix_a == 0) {
        dirs = STRIP_DIR_B;
    }
    if (dirs == STRIP_DIR_A) {
        bridge_set(on_counts(k_period, duty), 0, 0, 0);
        return;
    }
    if (dirs == STRIP_DIR_B) {
        bridge_set(0, 0, on_counts(k_period, duty), 0);
        return;
    }
    /* anti-parallel: A in [0, pa), B in [pa, period), a gap after each */
    constexpr uint32_t pmin = k_gap + 2 * k_min_on;
    static_assert(2 * pmin < k_period, "LK_STRIP_MIN_PULSE_NS too long");
    uint32_t pa = k_period * mix_a / 1000;
    if (pa < pmin) {
        pa = pmin;
    } else if (pa > k_period - pmin) {
        pa = k_period - pmin;
    }
    bridge_set(on_counts(pa - k_gap, duty), 0, on_counts(k_period - pa - k_gap, duty), pa);
}

#if CONFIG_PM_ENABLE
/* Keeps the bridge PWM running through light sleep: its clock (crystal), the clock gates and the power domain. This
 * is what LEDC_SLEEP_MODE_KEEP_ALIVE does, but that cannot be switched off again and would cost its current in
 * standby too. */
static void pwm_in_sleep(bool keep)
{
    const auto gate = keep ? ESP_SLEEP_CLOCK_OPTION_UNGATE : ESP_SLEEP_CLOCK_OPTION_GATE;
    esp_sleep_sub_mode_config(ESP_SLEEP_DIG_USE_XTAL_MODE, keep);
    esp_sleep_clock_config(ESP_SLEEP_CLOCK_LEDC, gate);
    esp_sleep_clock_config(ESP_SLEEP_CLOCK_IOMUX, gate);
    /* Counted, like the calls of the ADC driver. Always both domains: after a sleep without TOP, ESP-IDF no longer
     * saves the radio's registers in a sleep with TOP on but MODEM off, and the chip crashes (version 1, fw 0.4.9). */
    const auto power = keep ? ESP_PD_OPTION_ON : ESP_PD_OPTION_OFF;
    esp_sleep_pd_config(ESP_PD_DOMAIN_MODEM, power);
    esp_sleep_pd_config(ESP_PD_DOMAIN_TOP, power);
}
#endif

/* The strip has settled: allows light sleep until the next look at it. true = woken by a command. */
static bool rest()
{
#if CONFIG_PM_ENABLE
#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
    const bool pwm = s_chopping;
#else
    const bool pwm = true; /* nothing would hold the pins */
#endif
    if (pwm) {
        pwm_in_sleep(true);
    }
    s_hold_pins = !pwm;
    esp_pm_lock_release(s_pm_lock);
#endif
    const bool command = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(k_rest_ms)) > 0;
#if CONFIG_PM_ENABLE
    esp_pm_lock_acquire(s_pm_lock);
    s_hold_pins = false;
    if (pwm) {
        pwm_in_sleep(false);
    }
#endif
    return command;
}

static void power_down()
{
    bridge_off();
    gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_LED_EN, 0);
    dac_power_down();
    s_vled_mv = 0;
    s_strip_ma = 0;
#if CONFIG_PM_ENABLE
    esp_pm_lock_release(s_pm_lock);
#endif
}

/* Two measurements in one direction that look like a short instead of LEDs. The straight line through both
 * points shows from which voltage on current flows: 0 V for a short, the forward voltage for LEDs. Currents
 * between k_probe_trip_ma and k_probe_short_ma are left to the regulation (a resistor for testing). */
static bool looks_shorted(int mv0, int ua0, int mv1, int ua1)
{
    if (ua1 >= k_probe_trip_ma * 1000 && ua1 <= k_probe_short_ma * 1000) {
        return false;
    }
    return (int64_t)(ua1 - ua0) * (mv1 - k_probe_knee_mv) < (int64_t)ua1 * (mv1 - mv0);
}

/* Polarity test, see the header. Returns the kind of strip. */
static strip_kind_t probe()
{
    const int conduct = i_conduct_ma(imax_ma()) * 1000;
    struct {
        int kind;
        int ua;        /* last measurement */
        bool conducts;
    } dirs[2] = {{STRIP_DIR_A, 0, false}, {STRIP_DIR_B, 0, false}};
    auto drive = [](int dir) {
        bridge_drive(dir, k_duty_full, 0);
        vTaskDelay(pdMS_TO_TICKS(15));
        int ua = strip_ua(32);
        int mv = vled_mv();
        bridge_off();
        vTaskDelay(pdMS_TO_TICKS(k_settle_ms));
        /* pulled down to nothing: 2 A through the 0.48 Ohm of current feedback, a dead short */
        return ua > k_probe_short_ma * 1000 && mv < k_probe_short_mv ? -1 : ua;
    };
    auto report_short = [&dirs](int mv) {
        ESP_LOGE(TAG, "Short circuit at the strip output (%d mV: A %d uA, B %d uA)", mv, dirs[0].ua, dirs[1].ua);
        return STRIP_SHORT;
    };
    /* The lowest voltage first: white and blue-based LEDs do not conduct yet, a short does. A big string of red
     * or amber LEDs can conduct here too; the next step tells them apart (looks_shorted). */
    int mv0 = k_vset_min_mv;
    set_vset(mv0);
    for (auto &d : dirs) {
        d.ua = drive(d.kind);
        if (d.ua < 0) {
            return report_short(mv0);
        }
    }
    int knee = 0, extra = 2; /* steps the second direction still gets after the first conducts */
    for (int mv = CONFIG_LK_STRIP_PROBE_MV; mv <= CONFIG_LK_STRIP_VMAX_MV; mv += k_probe_step_mv) {
        set_vset(mv);
        for (auto &d : dirs) {
            if (d.conducts) {
                continue;
            }
            const int before = d.ua;
            d.ua = drive(d.kind);
            d.conducts = d.ua >= conduct;
            if (d.ua < 0 || (d.conducts && looks_shorted(mv0, before, mv, d.ua))) {
                return report_short(mv);
            }
        }
        mv0 = mv;
        if (dirs[0].conducts || dirs[1].conducts) {
            if (!knee) {
                knee = mv;
            }
            if ((dirs[0].conducts && dirs[1].conducts) || extra-- == 0) {
                break; /* both conduct, or the other direction had two more steps: ordinary strip */
            }
        }
    }
    s_v_knee_mv = knee;
    set_vset(k_vset_min_mv);
    const bool a = dirs[0].conducts, b = dirs[1].conducts;
    strip_kind_t kind = a && b ? STRIP_ANTIPARALLEL : a ? STRIP_DIR_A : b ? STRIP_DIR_B : STRIP_OPEN;
    static const char *const names[] = {"?", "ordinary, direction A", "ordinary, direction B", "anti-parallel",
                                        "nothing connected", "short"};
    ESP_LOGI(TAG, "Strip: %s (A %d uA, B %d uA, conducts from %d mV)", names[kind], dirs[0].ua, dirs[1].ua, knee);
    return kind;
}

/* Converter on, zero the current measurement, polarity test. false = strip must stay off. */
static bool power_up()
{
#if CONFIG_PM_ENABLE
    esp_pm_lock_acquire(s_pm_lock);
#endif
    bridge_off();
    /* DAC out of power-down, lowest voltage. Without the DAC the converter would start at 4.7..5.0 V
     * (feedback divider alone), so it stays off if the write fails. */
    esp_err_t err = set_vset(k_vset_min_mv);
    if (err != ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(5));
        err = set_vset(k_vset_min_mv);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "DAC does not answer (%s): strip stays off", esp_err_to_name(err));
        s_kind = STRIP_UNKNOWN;
        power_down();
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(2));
    gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_LED_EN, 1);
    vTaskDelay(pdMS_TO_TICKS(10)); /* converter soft start, INA190 and bridge supply */
    for (auto atten : k_attens) { /* all ranges: Imax can change while the strip is lit */
        isense_set_atten(atten);
        s_zero_uv[atten] = isense_uv();
    }
    isense_set_atten(isense_atten(imax_ma()));
    strip_kind_t kind = probe();
    s_kind = kind;
    if (kind == STRIP_OPEN || kind == STRIP_SHORT) {
        power_down();
        return false;
    }
    if (s_v_at_min_imax != imax_ma()) {
        s_v_at_min_mv = 0; /* Imax was changed since: the stored setting belongs to another current */
    }
    set_vset(s_v_at_min_mv ? s_v_at_min_mv - 200 : s_v_knee_mv - k_probe_step_mv);
    return true;
}

/* Finds the setting for the lowest regulated current with the strip on continuously (up to 0.5 s).
 * Needed once after a reset when the strip is switched on at a brightness too low to measure:
 * the strip is briefly brighter than requested. */
static void calibrate_min(int kind, uint32_t mix)
{
    bridge_drive(kind, k_duty_full, mix);
    const int ireg_min = ireg_min_ma(imax_ma());
    int ua = 0;
    for (int i = 0; i < 50; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        ua = strip_ua();
        const int err = ireg_min * 1000 - ua;
        if (err > -ireg_min * 50 && err < ireg_min * 50) { /* 5 % */
            break;
        }
        trim_vset(trim_step_uv(err, ireg_min), CONFIG_LK_STRIP_VMAX_MV);
    }
    s_v_at_min_mv = s_vset_mv;
    s_v_at_min_imax = imax_ma();
    ESP_LOGI(TAG, "Lowest regulated current %d mA: %d uA at %d mV", ireg_min, ua, s_v_at_min_mv);
}

/* Runs in the Matter thread: the strip switched itself off (open, short) -> tell Matter */
static void fault_work(intptr_t)
{
    s_want_on = false;
    s_lit = false;
    if (s_endpoint) {
        esp_matter_attr_val_t off = esp_matter_bool(false);
        attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &off);
    }
}

static void strip_task(void *)
{
    uint32_t gen = 0;
    int64_t cur = 0, from = 0, goal = 0; /* brightness 0..k_b_max */
    int step = 0, steps = 1;
    int over = 0, lost = 0;
    int quiet = 0;                       /* ticks in a row without a change, up to k_rest_after */
    int i_best = 0;                      /* highest current since switch-on or the last change of the mix */
    uint32_t last_mix = 0;
    bool on = false;
    for (;;) {
        if (!on) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            if (s_cmd_target.load() == 0) {
                gen = s_cmd_gen.load();
                continue;
            }
            if (!power_up()) {
                gen = s_cmd_gen.load();
                s_cmd_target = 0;
                LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(fault_work, 0));
                continue;
            }
            on = true;
            cur = 0;
            over = lost = quiet = 0;
            i_best = 0;
            gen = s_cmd_gen.load() - 1; /* take the pending command below */
        }
        uint32_t g = s_cmd_gen.load();
        if (g != gen) {
            gen = g;
            from = cur;
            goal = s_cmd_target.load();
            steps = (int)(s_cmd_fade_ms.load() / k_tick_ms);
            if (steps < 1) {
                steps = 1;
            }
            step = 0;
        }
        if (step < steps) {
            step++;
            cur = from + (goal - from) * step / steps;
        }
        if (cur == 0 && goal == 0) {
            power_down();
            on = false;
            ESP_LOGI(TAG, "Converter off");
            continue;
        }

        /* brightness -> average current, regulated current and on-time */
        const int imax = imax_ma(), ireg_min = ireg_min_ma(imax);
        const int i_floor = i_conduct_ma(imax), i_short = i_short_ma(imax);
        if (s_v_at_min_imax != imax) {
            s_v_at_min_mv = 0; /* Imax changed (buttons): the setting for the chopped current is void */
        }
        if (isense_atten(imax) != s_atten_i) {
            isense_set_atten(isense_atten(imax));
        }
        const int i_set_ua = (int)(cur * imax * 1000 / k_b_max), i_set = i_set_ua / 1000;
        uint32_t duty = k_duty_full;
        if (i_set < ireg_min) {
            duty = (uint32_t)(cur * imax * k_duty_full / k_b_max / ireg_min);
            if (duty < 1) {
                duty = 1;
            }
        }
        const int kind = s_kind.load();
        const uint32_t mix = s_cmd_mix.load();
        if (mix != last_mix) {
            last_mix = mix;
            i_best = 0; /* the other half may take less current */
        }
        if (i_set < i_floor) {
            /* too small to measure: use the known setting for the chopped current. Fading out without one: the
             * regulation has just come down to about this current, its last setting is good enough. */
            if (!s_v_at_min_mv && goal > 0 && goal * imax / k_b_max < i_floor) {
                calibrate_min(kind, mix);
            }
            if (s_v_at_min_mv) {
                set_vset(s_v_at_min_mv);
            }
        }
        bridge_drive(kind, duty, mix);
        if (quiet < k_rest_after) {
            vTaskDelay(pdMS_TO_TICKS(k_settle_ms));
        } /* else nothing has changed since the last look */

        const int i_ua = strip_ua(), i_meas = i_ua / 1000; /* average, including the pauses while chopping */
        int v = vled_mv();
        s_strip_ma = i_meas;
        s_vled_mv = v;

        if (i_meas > i_short) {
            if (++over >= 10) { /* 0.2 s: the loop first gets the chance to regulate down */
                ESP_LOGE(TAG, "Overcurrent %d mA: strip off", i_meas);
                s_kind = STRIP_SHORT;
                power_down();
                on = false;
                s_cmd_target = 0;
                LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(fault_work, 0));
                continue;
            }
        } else {
            over = 0;
        }

        /* Integrating regulator on the converter setting. With a chopped current the same error in the
         * average needs a larger voltage step. Too small to measure: setting from above. */
        bool steady = step >= steps && !over;
        if (i_set >= i_floor) {
            const int err_ua = (int)((int64_t)(i_set_ua - i_ua) * k_duty_full / duty);
            const int step_uv = trim_step_uv(err_ua, i_set > ireg_min ? i_set : ireg_min);
            /* the strip itself never gets more than LK_STRIP_VMAX_MV */
            int vmax = CONFIG_LK_STRIP_VMAX_MV + i_meas * k_droop_mohm / 1000;
            const int expected = i_set < i_best ? i_set : i_best;
            if (s_vset_mv + step_uv / 1000 < vmax || i_meas >= expected / 2) {
                lost = 0;
            } else if (++lost >= k_lost_ticks) {
                ESP_LOGW(TAG, "Only %d mA at the highest voltage (was %d mA): strip unplugged or shorted? Testing again",
                         i_meas, i_best);
                power_down();
                on = false;
                xTaskNotifyGive(s_task); /* back to the polarity test at once; the target stays */
                continue;
            }
            if (i_meas > i_best) {
                i_best = i_meas;
            }
            const int before = s_vset_mv;
            trim_vset(step_uv, vmax);
            steady = steady && !lost && abs(s_vset_mv - before) <= (quiet < k_rest_after ? k_steady_mv : k_wake_mv);
            if (duty < k_duty_full && err_ua > -ireg_min * 100 && err_ua < ireg_min * 100) { /* 10 % */
                s_v_at_min_mv = s_vset_mv; /* settled while chopping: the setting for the lowest regulated current */
                s_v_at_min_imax = imax;
            }
        }
        quiet = !steady ? 0 : quiet < k_rest_after ? quiet + 1 : quiet;
        if (quiet < k_rest_after) {
            vTaskDelay(pdMS_TO_TICKS(k_tick_ms - k_settle_ms));
        } else if (rest()) {
            quiet = 0;
        }
    }
}

/* ---------------------------------------------------------------- Matter thread */

/* Perceptual curve: current ~ level^2, then the weak-battery cap */
static uint32_t level_to_b(uint8_t level)
{
    if (level == 0) {
        return 0;
    }
    uint32_t l = level;
    uint32_t b = (l * l * k_b_max) / (254u * 254u);
    b = b * s_cap_pct / 100u;
    return b ? b : 1;
}

static void wake_task()
{
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

static void fade_to(uint32_t b, uint32_t ms)
{
    s_cmd_target = b;
    s_cmd_fade_ms = ms;
    s_cmd_gen++;
    s_lit = b > 0;
    wake_task();
}

static void apply(uint32_t fade_ms, uint32_t off_fade_ms)
{
    if (s_id_active) {
        return; /* Identify controls the strip; the target state is restored afterwards */
    }
    bool on = s_want_on && !s_inhibit.load();
    if (on) {
        bool was_on = s_lit;
        if (!was_on) {
            ESP_LOGI(TAG, "on (level %u, max %u%%)", s_level, s_cap_pct);
        }
        fade_to(level_to_b(s_adjusting ? 254 : s_level), was_on ? fade_ms : CONFIG_LK_FADE_ON_MS);
    } else if (s_lit) {
        ESP_LOGI(TAG, "off (fade-out %" PRIu32 " ms)", off_fade_ms);
        fade_to(0, off_fade_ms);
    }
    battery_notify_load_change();
}

/* ---------------------------------------------------------------- Identify */

static void id_stop()
{
    if (!s_id_active) {
        return;
    }
    esp_timer_stop(s_id_timer);
    s_id_active = false;
    ESP_LOGI(TAG, "Identify end");
    /* restore the target state (including fade-out if the strip should be off) */
    if (s_want_on && !s_inhibit.load()) {
        s_lit = true;
        apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS);
    } else {
        fade_to(0, CONFIG_LK_FADE_OFF_MS);
    }
}

static void id_step()
{
    if (!s_id_active) {
        return;
    }
    if (s_id_steps == 0) {
        id_stop();
        return;
    }
    if (s_id_steps > 0) {
        s_id_steps--;
    }
    s_id_phase_on = !s_id_phase_on;
    /* Identify blinks between full (possibly capped) and low brightness: the converter stays on */
    fade_to(s_id_phase_on ? level_to_b(254) : 1, s_id_fade_ms);
}

static void id_work(intptr_t)
{
    id_step();
}

static void id_timer_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(id_work, 0));
}

/* steps: number of half periods (on/off), <0 = endless until light_driver_identify_stop().
 * start_on: first half period bright (otherwise dark, so that a lit strip visibly blinks). */
static void id_start(int steps, uint32_t period_ms, uint32_t fade_ms, bool start_on = false)
{
    if (s_inhibit.load()) {
        ESP_LOGW(TAG, "Identify ignored: battery empty");
        return;
    }
    esp_timer_stop(s_id_timer);
    s_id_active = true;
    s_id_steps = steps;
    s_id_period_ms = period_ms;
    s_id_fade_ms = fade_ms;
    s_id_phase_on = !start_on; /* id_step() toggles */
    id_step();
    esp_timer_start_periodic(s_id_timer, (uint64_t)s_id_period_ms * 1000ULL);
    ESP_LOGI(TAG, "Identify start (steps=%d, %" PRIu32 " ms)", steps, period_ms);
}

void light_driver_identify_start()
{
    id_start(-1, CONFIG_LK_IDENTIFY_ON_MS, 0);
}

void light_driver_identify_stop()
{
    id_stop();
}

void light_driver_identify_effect(uint8_t effect_id)
{
    using Effect = Identify::EffectIdentifierEnum;
    switch (static_cast<Effect>(effect_id)) {
    case Effect::kBlink:          /* once 0.5 s on/off */
        id_start(2, 500, 0);
        break;
    case Effect::kBreathe:        /* 15 x 1 s smooth fade up and down */
        id_start(30, 500, 480);
        break;
    case Effect::kOkay:           /* two short flashes */
        id_start(4, 250, 0);
        break;
    case Effect::kChannelChange:  /* 8 s full brightness, then previous state */
        id_start(1, 8000, 0, true);
        break;
    case Effect::kFinishEffect:   /* finish the current period */
        if (s_id_active) {
            s_id_steps = s_id_phase_on ? 1 : 0;
        }
        break;
    case Effect::kStopEffect:
    default:
        id_stop();
        break;
    }
}

/* ---------------------------------------------------------------- API */

#if CONFIG_PM_ENABLE && CONFIG_PM_LIGHT_SLEEP_CALLBACKS
/* Called by the idle task with interrupts off, right before and after light sleep (or its attempt). A held pin keeps
 * its level although the peripheral domain loses its power; on the way back ESP-IDF has restored the registers of
 * LEDC and GPIO before the hold ends. Not held while awake, so that a reset switches the strip off (R10). */
static constexpr gpio_num_t k_strip_pins[] = {(gpio_num_t)CONFIG_LK_GPIO_LED_EN, (gpio_num_t)CONFIG_LK_GPIO_HB_A,
                                              (gpio_num_t)CONFIG_LK_GPIO_HB_B};

static esp_err_t sleep_enter_cb(int64_t, void *)
{
    if (s_hold_pins) {
        for (auto pin : k_strip_pins) {
            gpio_hold_en(pin);
        }
    }
    return ESP_OK;
}

static esp_err_t sleep_exit_cb(int64_t, void *)
{
    if (s_hold_pins) {
        for (auto pin : k_strip_pins) {
            gpio_hold_dis(pin);
        }
    }
    return ESP_OK;
}
#endif

esp_err_t light_driver_init()
{
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << CONFIG_LK_GPIO_LED_EN;
    io.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&io)); /* R10 pulls LED_EN low on the board */
    gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_LED_EN, 0);
    for (int pin : {CONFIG_LK_GPIO_LED_EN, CONFIG_LK_GPIO_HB_A, CONFIG_LK_GPIO_HB_B}) {
        gpio_hold_dis((gpio_num_t)pin); /* survives a reset during light sleep */
    }

    ledc_timer_config_t t = {};
    t.speed_mode = k_mode;
    t.duty_resolution = k_res;
    t.timer_num = k_timer;
    t.freq_hz = CONFIG_LK_STRIP_PWM_HZ;
    t.clk_cfg = LEDC_USE_XTAL_CLK; /* see k_res */
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    const struct { ledc_channel_t ch; int gpio; } chans[] = {{k_ch_a, CONFIG_LK_GPIO_HB_A}, {k_ch_b, CONFIG_LK_GPIO_HB_B}};
    for (auto &x : chans) {
        ledc_channel_config_t c = {};
        c.gpio_num = x.gpio;
        c.speed_mode = k_mode;
        c.channel = x.ch;
        c.timer_sel = k_timer;
        c.duty = 0;
        c.hpoint = 0;
        /* The default (NO_ALIVE_NO_PD) keeps the peripheral domain powered in standby. rest() decides while lit.
         * For the second channel the driver logs "create retention module failed": the first one has created it. */
        c.sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_ALLOW_PD;
        ESP_ERROR_CHECK(ledc_channel_config(&c));
        gpio_sleep_sel_dis((gpio_num_t)x.gpio); /* no separate pin setting for sleep: see rest() */
    }
    gpio_sleep_sel_dis((gpio_num_t)CONFIG_LK_GPIO_LED_EN);

    s_adc_lock = xSemaphoreCreateMutex();
    adc_unit_t unit;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(CONFIG_LK_GPIO_ISENSE, &unit, &s_ch_i));
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(CONFIG_LK_GPIO_VLED_SENSE, &unit, &s_ch_v));
    for (auto atten : k_attens) {
        s_cali_i[atten] = make_cali(s_ch_i, atten);
    }
    s_cali_v = make_cali(s_ch_v, ADC_ATTEN_DB_12);

    nvs_handle_t h;
    if (nvs_open(k_nvs_ns, NVS_READONLY, &h) == ESP_OK) {
        uint16_t ma = 0;
        if (nvs_get_u16(h, k_nvs_imax, &ma) == ESP_OK && ma >= k_imax_floor_ma) {
            s_imax_ma = ma > k_ilimit_ma ? k_ilimit_ma : ma;
        }
        nvs_close(h);
    }
    s_imax_saved_ma = imax_ma();
    ESP_LOGI(TAG, "Strip current at full brightness: %d mA (limit %d mA)", imax_ma(), k_ilimit_ma);

    ESP_ERROR_CHECK(i2c_bus_init());
    if (!i2c_probe(I2C_DEV_DAC)) {
        ESP_LOGE(TAG, "DAC MCP4725 does not answer: the strip cannot be regulated");
    }
    dac_store_power_down();
    dac_power_down();

    esp_timer_create_args_t a = {};
    a.callback = id_timer_cb;
    a.name = "identify";
    a.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&a, &s_id_timer));

#if CONFIG_PM_ENABLE
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "strip", &s_pm_lock));
#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
    esp_pm_sleep_cbs_register_config_t cbs = {};
    cbs.enter_cb = sleep_enter_cb;
    cbs.exit_cb = sleep_exit_cb;
    ESP_ERROR_CHECK(esp_pm_light_sleep_register_cbs(&cbs));
#endif
#endif
    if (xTaskCreate(strip_task, "strip", 4096, nullptr, 6, &s_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t light_driver_set_power(bool on)
{
    s_want_on = on;
    apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS);
    return ESP_OK;
}

esp_err_t light_driver_set_level(uint8_t matter_level)
{
    if (matter_level == 0xFF) { /* null */
        return ESP_OK;
    }
    s_level = matter_level ? matter_level : 1;
    if (s_lit) {
        apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS);
    }
    return ESP_OK;
}

void light_driver_set_mix(uint16_t a_permille)
{
    s_cmd_mix = a_permille > 1000 ? 1000 : a_permille;
    wake_task();
}

uint16_t light_driver_get_mix()
{
    return s_cmd_mix.load();
}

esp_err_t light_driver_apply_from_matter(uint16_t endpoint_id)
{
    s_endpoint = endpoint_id;
    esp_matter_attr_val_t val = {};
    if (attribute::get_val(endpoint_id, LevelControl::Id, LevelControl::Attributes::CurrentLevel::Id, &val) == ESP_OK &&
        val.type != ESP_MATTER_VAL_TYPE_INVALID) {
        uint8_t l = val.val.u8; /* nullable: 0xFF = null */
        s_level = (l == 0 || l == 0xFF) ? 254 : l;
    }
    if (attribute::get_val(endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id, &val) == ESP_OK) {
        s_want_on = val.val.b;
    }
    apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS);
    return ESP_OK;
}

void light_driver_set_inhibit(bool inhibit)
{
    if (s_inhibit.exchange(inhibit) != inhibit) {
        ESP_LOGW(TAG, "Battery inhibit %s", inhibit ? "ACTIVE" : "released");
        if (inhibit) {
            id_stop();
        }
        /* battery empty: fade out slowly instead of a hard cut */
        apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_LOWBAT_OFF_FADE_MS);
    }
}

bool light_driver_is_inhibited()
{
    return s_inhibit.load();
}

void light_driver_set_cap(uint8_t max_pct)
{
    if (max_pct < 1) {
        max_pct = 1;
    } else if (max_pct > 100) {
        max_pct = 100;
    }
    if (max_pct == s_cap_pct) {
        return;
    }
    ESP_LOGW(TAG, "Brightness cap %u%% -> %u%%", s_cap_pct, max_pct);
    s_cap_pct = max_pct;
    if (s_lit && !s_id_active && s_want_on) {
        fade_to(level_to_b(s_level), CONFIG_LK_LOWBAT_CAP_FADE_MS);
    }
    battery_notify_load_change();
}

bool light_driver_is_lit()
{
    return s_lit;
}

uint32_t light_driver_load_permille()
{
    if (s_id_active) {
        return level_to_b(254) * 500u / k_b_max; /* blinking: bright about half the time */
    }
    if (!s_want_on || s_inhibit.load() || !s_lit) {
        return 0;
    }
    return level_to_b(s_level) * 1000u / k_b_max;
}

int light_driver_get_max_ma()
{
    return imax_ma();
}

int light_driver_adjust_max(int dir)
{
    int ma = imax_ma();
    int step = ma / 20 > 1 ? ma / 20 : 1; /* 5 % */
    ma += dir > 0 ? step : -step;
    ma = ma < k_imax_floor_ma ? k_imax_floor_ma : ma > k_ilimit_ma ? k_ilimit_ma : ma;
    s_imax_ma = ma;
    wake_task();
    if (!s_adjusting) {
        s_adjusting = true; /* the effect is only visible at full brightness */
        apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS);
    }
    return ma;
}

void light_driver_save_max()
{
    if (s_adjusting) {
        s_adjusting = false;
        apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS); /* back to the level that was set */
    }
    int ma = imax_ma();
    if (ma == s_imax_saved_ma) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(k_nvs_ns, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u16(h, k_nvs_imax, (uint16_t)ma);
        nvs_commit(h);
        nvs_close(h);
        s_imax_saved_ma = ma;
    }
    ESP_LOGI(TAG, "Strip current at full brightness now %d mA", ma);
    battery_notify_load_change();
}

void light_driver_get_status(int *vled_mv, int *strip_ma, strip_kind_t *kind)
{
    if (vled_mv) {
        *vled_mv = s_vled_mv.load();
    }
    if (strip_ma) {
        *strip_ma = s_strip_ma.load();
    }
    if (kind) {
        *kind = (strip_kind_t)s_kind.load();
    }
}
