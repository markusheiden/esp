/*
 * Fairy light chain: TPS61023 boost (BOOST_EN) + AO3400 low-side switch (LED_PWM).
 *
 * Switching on: BOOST_EN=1 -> short delay -> PWM hardware fade to the target duty.
 * Switching off: PWM hardware fade to 0 -> then BOOST_EN=0 (timer).
 * While the boost is on, light sleep is blocked by a PM lock (LEDC does not keep running
 * reliably in light sleep; the LEDs draw many times the MCU current anyway).
 * When off, R10/R19 (pull-downs) hold both pins safely low. The peripheral domain with LEDC then loses its power in
 * light sleep; ESP-IDF restores the registers after waking up.
 *
 * Additionally:
 *   - brightness cap with a weak battery (cap in %, faded smoothly)
 *   - slow fade-out when the battery is empty (inhibit)
 *   - Identify: chain blinks (identify time) or plays an effect (TriggerEffect)
 *
 * All public functions run in the Matter thread (attribute callbacks, ScheduleWork).
 * The esp_timer callbacks hand their work over via ScheduleWork, so the state is never
 * accessed concurrently.
 */
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>
#include <inttypes.h>

#include <esp_matter.h>
#include <platform/PlatformManager.h>
#include <app_priv.h>

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "light";

static constexpr ledc_mode_t k_mode = LEDC_LOW_SPEED_MODE;
static constexpr ledc_channel_t k_channel = LEDC_CHANNEL_0;
static constexpr ledc_timer_t k_timer = LEDC_TIMER_0;
static constexpr ledc_timer_bit_t k_res = LEDC_TIMER_12_BIT;
static constexpr uint32_t k_duty_max = (1u << 12) - 1;
static constexpr uint32_t k_duty_full = k_duty_max * CONFIG_LK_MAX_DUTY_PCT / 100u; /* Matter level 254 */
static constexpr uint32_t k_duty_floor =   /* shortest pulse, start of the brightness curve */
    (uint32_t)((uint64_t)CONFIG_LK_PWM_MIN_PULSE_NS * CONFIG_LK_PWM_FREQ_HZ * (k_duty_max + 1) / 1000000000ULL);
static_assert(k_duty_floor < k_duty_full, "LK_PWM_MIN_PULSE_NS too long for LK_MAX_DUTY_PCT");
static constexpr uint32_t k_fade_cycles_max = 1023; /* LEDC hardware: PWM periods per fade step (10 bit) */

/* Target state */
static bool s_want_on = false;      /* from Matter */
static uint8_t s_level = 254;       /* Matter level 1..254 */
static std::atomic<bool> s_inhibit{false};
static uint8_t s_cap_pct = 100;     /* brightness cap (weak battery) */

/* Hardware */
static bool s_hw_on = false;        /* boost on, PM lock held */
static bool s_off_pending = false;  /* fade-out running, boost goes off afterwards */
static uint32_t s_off_gen = 0;      /* invalidates stale switch-off timers */
static int64_t s_off_end_us = 0;    /* end of the fade-out while s_off_pending */
static esp_timer_handle_t s_off_timer = nullptr;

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

/* Perceptual curve: duty ~ level^2 from the shortest pulse (LK_PWM_MIN_PULSE_NS) up to the maximum duty
 * (Matter level 254 = LK_MAX_DUTY_PCT); the weak-battery cap scales the part above the shortest pulse */
static uint32_t level_to_duty(uint8_t level)
{
    if (level == 0) {
        return 0;
    }
    uint32_t l = level;
    uint32_t duty = (l * l * (k_duty_full - k_duty_floor)) / (254u * 254u);
    duty = k_duty_floor + duty * s_cap_pct / 100u;
    return duty ? duty : 1;
}

/* Returns the actual fade time: the hardware holds one duty step for at most k_fade_cycles_max PWM periods
 * (44 ms at 23 kHz), so a slow fade over few steps (dimmed chain) ends sooner. */
static uint32_t fade_to(uint32_t duty, uint32_t ms)
{
    ledc_fade_stop(k_mode, k_channel);
    uint32_t cur = ledc_get_duty(k_mode, k_channel);
    uint32_t steps = duty > cur ? duty - cur : cur - duty;
    uint32_t max_ms = (uint32_t)((uint64_t)steps * k_fade_cycles_max * 1000u / CONFIG_LK_PWM_FREQ_HZ);
    if (ms > max_ms) {
        ms = max_ms;
    }
    if (ms == 0) {
        ledc_set_duty(k_mode, k_channel, duty);
        ledc_update_duty(k_mode, k_channel);
    } else {
        ledc_set_fade_time_and_start(k_mode, k_channel, duty, ms, LEDC_FADE_NO_WAIT);
    }
    return ms;
}

static void hw_power_on()
{
    if (s_off_pending) {
        /* cancel the fade-out: boost is still on */
        s_off_pending = false;
        s_off_gen++;
        esp_timer_stop(s_off_timer);
    }
    if (s_hw_on) {
        return;
    }
#if CONFIG_PM_ENABLE
    esp_pm_lock_acquire(s_pm_lock);
#endif
    gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_BOOST_EN, 1);
    vTaskDelay(pdMS_TO_TICKS(CONFIG_LK_BOOST_SETTLE_MS));
    s_hw_on = true;
}

static void hw_power_off_now()
{
    ledc_fade_stop(k_mode, k_channel);
    ledc_set_duty(k_mode, k_channel, 0);
    ledc_update_duty(k_mode, k_channel);
    gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_BOOST_EN, 0);
    s_hw_on = false;
    s_off_pending = false;
#if CONFIG_PM_ENABLE
    esp_pm_lock_release(s_pm_lock);
#endif
}

static void off_work(intptr_t gen)
{
    if (s_off_pending && (uint32_t)gen == s_off_gen) {
        hw_power_off_now();
        ESP_LOGI(TAG, "Boost off");
    }
}

static void off_timer_cb(void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(off_work, (intptr_t)s_off_gen));
}

/* Fade out, then switch the boost off. A fade-out already in progress is not restarted
 * (otherwise e.g. the slow low-battery fade would be overtaken by a normal off). */
static void fade_off(uint32_t ms)
{
    if (!s_hw_on || s_off_pending) {
        return;
    }
    if (ms == 0) {
        hw_power_off_now();
        return;
    }
    ms = fade_to(0, ms);
    s_off_pending = true;
    s_off_end_us = esp_timer_get_time() + ms * 1000LL;
    s_off_gen++;
    esp_timer_stop(s_off_timer);
    esp_timer_start_once(s_off_timer, (uint64_t)(ms + 50) * 1000ULL);
}

static void apply(uint32_t fade_ms, uint32_t off_fade_ms)
{
    if (s_id_active) {
        return; /* Identify controls the chain; the target state is restored afterwards */
    }
    bool on = s_want_on && !s_inhibit.load();
    if (on) {
        bool was_on = s_hw_on && !s_off_pending;
        if (!s_hw_on) {
            battery_notify_switch_on(); /* unloaded Vbat, before the boost starts */
        }
        hw_power_on();
        if (!was_on) {
            ESP_LOGI(TAG, "on (level %u, max %u%%)", s_level, s_cap_pct);
        }
        fade_ms = fade_to(level_to_duty(s_level), was_on ? fade_ms : CONFIG_LK_FADE_ON_MS);
    } else {
        if (s_hw_on && !s_off_pending) {
            ESP_LOGI(TAG, "off (fade-out %" PRIu32 " ms)", off_fade_ms);
        }
        fade_off(off_fade_ms);
        /* a slower fade-out that is already running goes on */
        int64_t left_us = s_off_pending ? s_off_end_us - esp_timer_get_time() : 0;
        fade_ms = left_us > 0 ? (uint32_t)(left_us / 1000) : 0;
    }
    battery_notify_load_change(fade_ms);
    /* Debug only: Matter transitions produce many level steps */
    ESP_LOGD(TAG, "want=%d level=%u cap=%u%% inhibit=%d -> hw=%d", s_want_on, s_level, s_cap_pct,
             s_inhibit.load(), s_hw_on && !s_off_pending);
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
    /* restore the target state (including fade-out if the chain should be off) */
    if (s_want_on && !s_inhibit.load()) {
        apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS);
    } else {
        fade_off(CONFIG_LK_FADE_OFF_MS);
        battery_notify_load_change(CONFIG_LK_FADE_OFF_MS);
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
    /* Identify blinks at full (possibly capped) brightness */
    fade_to(s_id_phase_on ? level_to_duty(254) : 0, s_id_fade_ms);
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
 * start_on: first half period bright (otherwise dark, so that a lit chain visibly blinks). */
static void id_start(int steps, uint32_t period_ms, uint32_t fade_ms, bool start_on = false)
{
    if (s_inhibit.load()) {
        ESP_LOGW(TAG, "Identify ignored: battery empty");
        return;
    }
    esp_timer_stop(s_id_timer);
    hw_power_on();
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

esp_err_t light_driver_init()
{
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << CONFIG_LK_GPIO_BOOST_EN;
    io.mode = GPIO_MODE_OUTPUT;
    io.pull_down_en = GPIO_PULLDOWN_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_BOOST_EN, 0);

    ledc_timer_config_t t = {};
    t.speed_mode = k_mode;
    t.duty_resolution = k_res;
    t.timer_num = k_timer;
    t.freq_hz = CONFIG_LK_PWM_FREQ_HZ;
    t.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&t));

    ledc_channel_config_t c = {};
    c.gpio_num = CONFIG_LK_GPIO_LED_PWM;
    c.speed_mode = k_mode;
    c.channel = k_channel;
    c.timer_sel = k_timer;
    c.duty = 0;
    c.hpoint = 0;
    c.sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_ALLOW_PD; /* the default keeps the peripheral domain powered in standby */
    ESP_ERROR_CHECK(ledc_channel_config(&c));
    ESP_ERROR_CHECK(ledc_fade_func_install(0));

    esp_timer_create_args_t a = {};
    a.callback = off_timer_cb;
    a.name = "light_off";
    ESP_ERROR_CHECK(esp_timer_create(&a, &s_off_timer));
    a.callback = id_timer_cb;
    a.name = "identify";
    a.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&a, &s_id_timer));

#if CONFIG_PM_ENABLE
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "fairy_light", &s_pm_lock));
#endif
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
    if (s_hw_on && !s_off_pending) {
        apply(CONFIG_LK_FADE_LEVEL_MS, CONFIG_LK_FADE_OFF_MS);
    }
    return ESP_OK;
}

esp_err_t light_driver_apply_from_matter(uint16_t endpoint_id)
{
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
    if (s_hw_on && !s_off_pending && !s_id_active) {
        fade_to(level_to_duty(s_level), CONFIG_LK_LOWBAT_CAP_FADE_MS);
    }
    battery_notify_load_change(CONFIG_LK_LOWBAT_CAP_FADE_MS);
}

bool light_driver_is_identifying()
{
    return s_id_active;
}

uint32_t light_driver_load_ppm()
{
    if (s_id_active) {
        return (uint32_t)(level_to_duty(254) * 500000ULL / k_duty_max); /* blinking: bright about half the time */
    }
    if (!s_want_on || s_inhibit.load() || !s_hw_on || s_off_pending) {
        return 0;
    }
    return (uint32_t)(level_to_duty(s_level) * 1000000ULL / k_duty_max);
}
