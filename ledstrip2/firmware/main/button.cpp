/*
 * Four buttons (active low, internal pull-ups, all on low-power pins so they wake the chip):
 *   on/off (GPIO9, BOOT)  press -> strip on/off at once        hold 10 s -> factory reset
 *   +  (GPIO10)           press -> brighter, hold -> keeps stepping; switches the strip on if it is off
 *   -  (GPIO11)           press -> darker, hold -> keeps stepping (never below the lowest level)
 *   + pressed at full brightness and held 3 s -> raises the strip current that "full" stands for, as long
 *   as it is held; - pressed at the lowest brightness and held 3 s -> lowers it. While it changes, the strip
 *   shows full brightness; on release it returns to the level that was set. This is how the device is
 *   matched to an unknown strip by eye (kept in NVS, see light_driver.cpp).
 *   mode (GPIO12)         press -> next mode on release        hold 3 s -> charge to 100 % once (toggle)
 * Modes: Colour Temperature Light: warm -> neutral -> cold. Dimmable Light with an anti-parallel
 * strip: both halves -> half A -> half B (kept in NVS). An ordinary strip has no modes.
 * Everything goes through the Matter data model, so Apple Home sees the state.
 *
 * The contact can open for more than 100 ms during one press (seen on a version 1 board). The button component takes
 * that for a double click, which is why its click events are not used: for on/off and mode every contact within
 * k_same_press_us belongs to one press. Not for + and -: there, quick presses are meant as several steps.
 */
#include <esp_log.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <esp_matter.h>
#include <app/icd/server/ICDNotifier.h>
#include <platform/PlatformManager.h>
#include <iot_button.h>
#include <button_gpio.h>
#include <nvs.h>

#include <app_priv.h>

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "button";
static uint16_t s_endpoint = 0;
[[maybe_unused]] static const char *k_nvs_ns = "strip", *k_nvs_mix = "mix"; /* Dimmable Light only */

static bool get_on()
{
    esp_matter_attr_val_t val = {};
    return attribute::get_val(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &val) == ESP_OK && val.val.b;
}

static bool set_on(bool on)
{
    if (on && light_driver_is_inhibited()) {
        ESP_LOGW(TAG, "Battery too low - refusing to switch on");
        return false;
    }
    esp_matter_attr_val_t nv = esp_matter_bool(on);
    attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &nv);
    return true;
}

static void notify()
{
    /* briefly enter active mode so the state reaches the controllers quickly */
    chip::app::ICDNotifier::GetInstance().NotifyNetworkActivityNotification();
}

static void toggle_work(intptr_t)
{
    set_on(!get_on());
    notify();
}

static constexpr int64_t k_max_hold_us = 3000000;   /* hold at the end stop this long before Imax changes */
static constexpr int64_t k_max_step_us = 250000;    /* then one 5 % step per period */
static int s_end_dir = 0;                           /* press began at the end stop in this direction */
static int64_t s_press_us = 0, s_step_us = 0;

/* arg: +1 brighter, -1 darker (press); +2 / -2: the same while the button is held; 0: released */
static void level_work(intptr_t arg)
{
    if (arg == 0) {
        s_end_dir = 0;
        light_driver_save_max();
        return;
    }
    const bool held = arg == 2 || arg == -2;
    const int dir = arg > 0 ? 1 : -1;
    esp_matter_attr_val_t val = {};
    if (attribute::get_val(s_endpoint, LevelControl::Id, LevelControl::Attributes::CurrentLevel::Id, &val) != ESP_OK) {
        return;
    }
    int level = (val.val.u8 == 0 || val.val.u8 == 0xFF) ? 254 : val.val.u8;
    const int64_t now = esp_timer_get_time();
    if (!held) {
        /* only a press that begins at the end stop can change Imax: holding "+" from a low level stops at 100 % */
        s_end_dir = get_on() && level == (dir > 0 ? 254 : 1) ? dir : 0;
        s_press_us = s_step_us = now;
    } else if (s_end_dir == dir && get_on()) {
        if (now - s_press_us >= k_max_hold_us && now - s_step_us >= k_max_step_us) {
            s_step_us = now;
            ESP_LOGI(TAG, "Strip current at full brightness: %d mA", light_driver_adjust_max(dir));
        }
        return;
    }
    if (!get_on()) {
        if (dir < 0 || !set_on(true)) {
            return; /* "-" does not switch on */
        }
    } else {
        level += (int)dir * CONFIG_LK_BRIGHTNESS_STEP;
    }
    level = level < 1 ? 1 : level > 254 ? 254 : level;
    esp_matter_attr_val_t nv = esp_matter_nullable_uint8(nullable<uint8_t>((uint8_t)level));
    attribute::update(s_endpoint, LevelControl::Id, LevelControl::Attributes::CurrentLevel::Id, &nv);
    notify();
}

static void mode_work(intptr_t)
{
#if CONFIG_LK_COLOR_TEMPERATURE_LIGHT
    esp_matter_attr_val_t val = {}, lo = {}, hi = {};
    using namespace ColorControl::Attributes;
    if (attribute::get_val(s_endpoint, ColorControl::Id, ColorTemperatureMireds::Id, &val) != ESP_OK ||
        attribute::get_val(s_endpoint, ColorControl::Id, ColorTempPhysicalMinMireds::Id, &lo) != ESP_OK ||
        attribute::get_val(s_endpoint, ColorControl::Id, ColorTempPhysicalMaxMireds::Id, &hi) != ESP_OK) {
        return;
    }
    uint16_t mid = (uint16_t)((lo.val.u16 + hi.val.u16) / 2);
    /* warm (max mireds) -> neutral -> cold (min mireds) -> warm */
    uint16_t next = val.val.u16 > mid ? mid : val.val.u16 > lo.val.u16 ? lo.val.u16 : hi.val.u16;
    esp_matter_attr_val_t nv = esp_matter_uint16(next);
    attribute::update(s_endpoint, ColorControl::Id, ColorTemperatureMireds::Id, &nv);
    notify();
#else
    strip_kind_t kind = STRIP_UNKNOWN;
    light_driver_get_status(nullptr, nullptr, &kind);
    if (kind != STRIP_ANTIPARALLEL) {
        ESP_LOGI(TAG, "Mode: this strip has no modes");
        return;
    }
    uint16_t mix = light_driver_get_mix();
    mix = mix == 500 ? 1000 : mix == 1000 ? 0 : 500;
    light_driver_set_mix(mix);
    nvs_handle_t h;
    if (nvs_open(k_nvs_ns, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u16(h, k_nvs_mix, mix);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "Mode: %s", mix == 500 ? "both halves" : mix == 1000 ? "half A" : "half B");
#endif
}

/* The button callbacks run in the esp_timer task */
static constexpr int64_t k_same_press_us = 400000;
static int64_t s_on_off_released_us = -k_same_press_us, s_mode_released_us = -k_same_press_us;
static bool s_mode_pending = false;     /* mode button pressed, neither released nor held for 3 s yet */

static void on_off_press_cb(void *, void *)
{
    if (esp_timer_get_time() - s_on_off_released_us >= k_same_press_us) {
        LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(toggle_work, 0));
    }
}

static void on_off_release_cb(void *, void *)
{
    s_on_off_released_us = esp_timer_get_time();
}

/* usr_data: the argument of level_work */
static void level_cb(void *, void *arg)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(level_work, (intptr_t)arg));
}

static void mode_press_cb(void *, void *)
{
    if (esp_timer_get_time() - s_mode_released_us >= k_same_press_us) {
        s_mode_pending = true;
    }
}

static void mode_release_cb(void *, void *)
{
    s_mode_released_us = esp_timer_get_time();
    if (s_mode_pending) {
        s_mode_pending = false;
        LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(mode_work, 0));
    }
}

static void full_charge_cb(void *, void *)
{
    s_mode_pending = false;
    bool full = battery_toggle_full_charge();
    ESP_LOGI(TAG, "Charge to 100 %% %s", full ? "requested (until unplugged)" : "cancelled");
    /* feedback: one blink = requested, two = cancelled */
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(
        [](intptr_t f) { light_driver_identify_effect(f ? 0 /* Blink */ : 2 /* Okay */); }, full));
}

static void reset_cb(void *, void *)
{
    ESP_LOGW(TAG, "Factory reset ...");
    esp_matter::factory_reset();
}

static button_handle_t make(int gpio)
{
    button_handle_t handle = nullptr;
    button_config_t btn_cfg = {};
    btn_cfg.long_press_time = 600; /* hold-repeat of +/- starts after this */
    button_gpio_config_t gpio_cfg = {};
    gpio_cfg.gpio_num = gpio;
    gpio_cfg.active_level = 0;
    gpio_cfg.enable_power_save = true;
    if (iot_button_new_gpio_device(&btn_cfg, &gpio_cfg, &handle) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create button on GPIO%d", gpio);
        return nullptr;
    }
    return handle;
}

/* Called when all buttons are released and idle again. espressif/button 4.2.3 switches the EXT1 wake-up of a pin off at
 * its first press (a held button would keep waking the chip) and never on again; without the peripheral domain nothing
 * else can wake the chip. */
static void wake_on_buttons(void *)
{
    esp_sleep_enable_ext1_wakeup_io(1ULL << CONFIG_LK_GPIO_BUTTON | 1ULL << CONFIG_LK_GPIO_BUTTON_UP |
                                        1ULL << CONFIG_LK_GPIO_BUTTON_DOWN | 1ULL << CONFIG_LK_GPIO_BUTTON_MODE,
                                    ESP_EXT1_WAKEUP_ANY_LOW);
}

esp_err_t button_init(uint16_t endpoint_id)
{
    s_endpoint = endpoint_id;
#if !CONFIG_LK_COLOR_TEMPERATURE_LIGHT
    nvs_handle_t h;
    if (nvs_open(k_nvs_ns, NVS_READONLY, &h) == ESP_OK) {
        uint16_t mix = 500;
        if (nvs_get_u16(h, k_nvs_mix, &mix) == ESP_OK) {
            light_driver_set_mix(mix);
        }
        nvs_close(h);
    }
#endif
    button_handle_t on_off = make(CONFIG_LK_GPIO_BUTTON), up = make(CONFIG_LK_GPIO_BUTTON_UP),
                    down = make(CONFIG_LK_GPIO_BUTTON_DOWN), mode = make(CONFIG_LK_GPIO_BUTTON_MODE);
    if (!on_off || !up || !down || !mode) {
        return ESP_FAIL;
    }
    button_power_save_config_t power_save = {};
    power_save.enter_power_save_cb = wake_on_buttons;
    ESP_ERROR_CHECK(iot_button_register_power_save_cb(&power_save));
    button_event_args_t args = {};
    iot_button_register_cb(on_off, BUTTON_PRESS_DOWN, nullptr, on_off_press_cb, nullptr);
    iot_button_register_cb(on_off, BUTTON_PRESS_UP, nullptr, on_off_release_cb, nullptr);
    args.long_press.press_time = 10000;
    iot_button_register_cb(on_off, BUTTON_LONG_PRESS_START, &args, reset_cb, nullptr);

    /* +/-: one step per press, further steps while held (period: CONFIG_BUTTON_LONG_PRESS_HOLD_SERIAL_TIME_MS) */
    iot_button_register_cb(up, BUTTON_PRESS_DOWN, nullptr, level_cb, (void *)1);
    iot_button_register_cb(up, BUTTON_LONG_PRESS_HOLD, nullptr, level_cb, (void *)2);
    iot_button_register_cb(up, BUTTON_PRESS_UP, nullptr, level_cb, (void *)0);
    iot_button_register_cb(down, BUTTON_PRESS_DOWN, nullptr, level_cb, (void *)-1);
    iot_button_register_cb(down, BUTTON_LONG_PRESS_HOLD, nullptr, level_cb, (void *)-2);
    iot_button_register_cb(down, BUTTON_PRESS_UP, nullptr, level_cb, (void *)0);

    iot_button_register_cb(mode, BUTTON_PRESS_DOWN, nullptr, mode_press_cb, nullptr);
    iot_button_register_cb(mode, BUTTON_PRESS_UP, nullptr, mode_release_cb, nullptr);
    args.long_press.press_time = 3000;
    iot_button_register_cb(mode, BUTTON_LONG_PRESS_START, &args, full_charge_cb, nullptr);
    return ESP_OK;
}
