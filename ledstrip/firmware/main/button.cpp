/*
 * Button on GPIO9 (BOOT):
 *   short press  -> chain on/off (via the Matter data model, so Apple Home sees the state)
 *   hold 10 s    -> factory reset (clears the Matter commissioning)
 * The button wakes the chip from light sleep (enable_power_save and wake_on_button).
 */
#include <esp_log.h>
#include <esp_sleep.h>
#include <esp_matter.h>
#include <app/icd/server/ICDNotifier.h>
#include <platform/PlatformManager.h>
#include <iot_button.h>
#include <button_gpio.h>

#include <app_priv.h>

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "button";
static uint16_t s_endpoint = 0;

static void toggle_work(intptr_t)
{
    esp_matter_attr_val_t val = {};
    if (attribute::get_val(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &val) != ESP_OK) {
        return;
    }
    if (!val.val.b && light_driver_is_inhibited()) {
        ESP_LOGW(TAG, "Battery too low - refusing to switch on");
        return;
    }
    esp_matter_attr_val_t nv = esp_matter_bool(!val.val.b);
    attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &nv);
    /* briefly enter active mode so the state reaches the controllers quickly */
    chip::app::ICDNotifier::GetInstance().NotifyNetworkActivityNotification();
}

static void click_cb(void *, void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(toggle_work, 0));
}

static void reset_cb(void *, void *)
{
    ESP_LOGW(TAG, "Factory reset ...");
    esp_matter::factory_reset();
}

/* Called when the button is released and idle again. espressif/button 4.2.3 switches the EXT1 wake-up off at the first
 * press (a held button would keep waking the chip) and never on again; with peripheral power-down enabled nothing else
 * wakes the chip. */
static void wake_on_button(void *)
{
    esp_sleep_enable_ext1_wakeup_io(1ULL << CONFIG_LK_GPIO_BUTTON, ESP_EXT1_WAKEUP_ANY_LOW);
}

esp_err_t button_init(uint16_t endpoint_id)
{
    s_endpoint = endpoint_id;
    button_handle_t handle = nullptr;
    const button_config_t btn_cfg = {};
    button_gpio_config_t gpio_cfg = {};
    gpio_cfg.gpio_num = CONFIG_LK_GPIO_BUTTON;
    gpio_cfg.active_level = 0;
    gpio_cfg.enable_power_save = true;
    if (iot_button_new_gpio_device(&btn_cfg, &gpio_cfg, &handle) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create button");
        return ESP_FAIL;
    }
    iot_button_register_cb(handle, BUTTON_SINGLE_CLICK, nullptr, click_cb, nullptr);
    button_event_args_t args = {};
    args.long_press.press_time = 10000;
    iot_button_register_cb(handle, BUTTON_LONG_PRESS_START, &args, reset_cb, nullptr);
    button_power_save_config_t power_save = {};
    power_save.enter_power_save_cb = wake_on_button;
    ESP_ERROR_CHECK(iot_button_register_power_save_cb(&power_save));
    return ESP_OK;
}
