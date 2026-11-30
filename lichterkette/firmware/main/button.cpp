/*
 * Taster an GPIO9 (BOOT):
 *   kurz druecken  -> Kette an/aus (ueber das Matter-Datenmodell, damit Apple Home den Zustand sieht)
 *   10 s halten    -> Werksreset (Matter-Kopplung loeschen)
 * Der Taster weckt den Chip aus Light Sleep (enable_power_save).
 */
#include <esp_log.h>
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
        ESP_LOGW(TAG, "Akku zu leer - Einschalten verweigert");
        return;
    }
    esp_matter_attr_val_t nv = esp_matter_bool(!val.val.b);
    attribute::update(s_endpoint, OnOff::Id, OnOff::Attributes::OnOff::Id, &nv);
    /* kurz in den Active Mode, damit der Zustand zuegig an die Controller geht */
    chip::app::ICDNotifier::GetInstance().NotifyNetworkActivityNotification();
}

static void click_cb(void *, void *)
{
    LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(toggle_work, 0));
}

static void reset_cb(void *, void *)
{
    ESP_LOGW(TAG, "Werksreset ...");
    esp_matter::factory_reset();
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
        ESP_LOGE(TAG, "Taster konnte nicht angelegt werden");
        return ESP_FAIL;
    }
    iot_button_register_cb(handle, BUTTON_SINGLE_CLICK, nullptr, click_cb, nullptr);
    button_event_args_t args = {};
    args.long_press.press_time = 10000;
    iot_button_register_cb(handle, BUTTON_LONG_PRESS_START, &args, reset_cb, nullptr);
    return ESP_OK;
}
