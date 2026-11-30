/*
 * OTA-Rollback.
 *
 * Matter-OTA (Requestor, Image-Download per BDX) erledigt das SDK. Es bestaetigt eine neue
 * Firmware aber nie; mit CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE startet sie im Zustand
 * "pending verify". Diese Datei entscheidet, wann sie gut ist:
 *   - Geraet gekoppelt (mind. ein Fabric): sobald es wieder im Thread-Netz haengt
 *     (nur dann ist es fuer Steuerung und weitere OTA-Updates erreichbar),
 *   - Geraet ungekoppelt: sobald der Matter-Server laeuft.
 * Passiert das nicht binnen CONFIG_LK_OTA_VALIDATE_TIMEOUT_S, wird die neue Firmware
 * verworfen und die vorherige gestartet. Stuerzt die neue Firmware vorher ab, faellt der
 * Bootloader beim naechsten Start ebenfalls zurueck.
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
        ESP_LOGW(TAG, "Neue Firmware bestaetigt (%s)", why);
    } else {
        ESP_LOGE(TAG, "Bestaetigen fehlgeschlagen: %s", esp_err_to_name(err));
    }
}

static void timeout_cb(void *)
{
    if (s_pending) {
        ESP_LOGE(TAG, "Neue Firmware nicht bestaetigt - zurueck zur vorherigen");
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
    ESP_LOGW(TAG, "Neue Firmware %s laeuft auf Probe (%d s)", esp_app_get_description()->version,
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
            confirm("ungekoppelt, Server bereit");
        }
        break;
    case DeviceEventType::kThreadConnectivityChange:
        if (event->ThreadConnectivityChange.Result == kConnectivity_Established) {
            confirm("Thread verbunden");
        }
        break;
    default:
        break;
    }
}
