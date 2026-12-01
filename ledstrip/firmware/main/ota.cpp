/*
 * OTA rollback.
 *
 * The SDK handles Matter OTA (requestor, image download via BDX), but it never confirms a
 * new firmware; with CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE it boots in the "pending verify"
 * state. This file decides when it is good:
 *   - device commissioned (at least one fabric): as soon as it is back on the Thread network
 *     (only then can it be controlled and receive further OTA updates),
 *   - device not commissioned: as soon as the Matter server is running.
 * If that does not happen within CONFIG_LK_OTA_VALIDATE_TIMEOUT_S, the new firmware is
 * discarded and the previous one is started. If the new firmware crashes before that, the
 * bootloader also falls back on the next boot.
 */
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>

#include <esp_matter.h>
#include <app/server/Server.h>
#include <app_priv.h>

static const char *TAG = "ota";

static bool s_pending = false;
static esp_timer_handle_t s_timer = nullptr;

static void confirm(const char *why)
{
    if (!s_pending) {
        return;
    }
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        s_pending = false;
        esp_timer_stop(s_timer);
        ESP_LOGW(TAG, "New firmware confirmed (%s)", why);
    } else {
        ESP_LOGE(TAG, "Confirming failed: %s", esp_err_to_name(err));
    }
}

static void timeout_cb(void *)
{
    if (s_pending) {
        ESP_LOGE(TAG, "New firmware not confirmed - rolling back to the previous one");
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
}

void ota_validation_start()
{
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_PENDING_VERIFY) {
        return;
    }
    s_pending = true;
    esp_timer_create_args_t a = {};
    a.callback = timeout_cb;
    a.name = "ota_validate";
    ESP_ERROR_CHECK(esp_timer_create(&a, &s_timer));
    ESP_ERROR_CHECK(esp_timer_start_once(s_timer, (uint64_t)CONFIG_LK_OTA_VALIDATE_TIMEOUT_S * 1000000ULL));
    ESP_LOGW(TAG, "New firmware %s on trial (%d s)", esp_app_get_description()->version,
             CONFIG_LK_OTA_VALIDATE_TIMEOUT_S);
}

void ota_validation_on_event(const chip::DeviceLayer::ChipDeviceEvent *event)
{
    if (!s_pending) {
        return;
    }
    using namespace chip::DeviceLayer;
    switch (event->Type) {
    case DeviceEventType::kServerReady:
        if (chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) {
            confirm("not commissioned, server ready");
        }
        break;
    case DeviceEventType::kThreadConnectivityChange:
        if (event->ThreadConnectivityChange.Result == kConnectivity_Established) {
            confirm("Thread connected");
        }
        break;
    default:
        break;
    }
}
