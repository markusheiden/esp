/*
 * OTA updates: rollback and download speed.
 *
 * The SDK handles Matter OTA (requestor, image download via BDX), but it never confirms a
 * new firmware; with CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE it boots in the "pending verify"
 * state. This file decides when it is good:
 *   - device commissioned (at least one fabric): after CONFIG_LK_OTA_TRIAL_S on the Thread network without
 *     interruption (only then can it be controlled and receive further OTA updates),
 *   - device not commissioned: that long after the Matter server started.
 * If it is off the network for CONFIG_LK_OTA_VALIDATE_TIMEOUT_S, the new firmware is discarded and the previous one is
 * started. The bootloader does the same after any restart during the trial, a crash or the reset button.
 * Why the trial: 0.4.9 was confirmed on connecting and crashed 60 s later, after every start.
 *
 * Download: about 1700 blocks of 1 kB, one after the other, and each waits for the next Thread poll. With the 200 ms of
 * the ICD's active mode that took about 1 s per block (25 minutes). During a download the board polls every
 * k_download_poll_ms instead. Nothing has to end that: the ICD manager sets its own interval again whenever the
 * device goes idle, 5 s after the last message, also after a failed download.
 */
#include <inttypes.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>

#include <esp_matter.h>
#include <app/server/Server.h>
#include <platform/ConnectivityManager.h>
#include <platform/PlatformManager.h>
#include <app_priv.h>

static const char *TAG = "ota";

static constexpr uint32_t k_download_poll_ms = 20; /* OpenThread's minimum is 10 */

static bool s_pending = false;
static bool s_good = false; /* on the network, or not commissioned and running */
static esp_timer_handle_t s_timer = nullptr; /* s_good: end of the trial, otherwise rollback */

/* Runs in the Matter thread */
static void confirm(intptr_t)
{
    if (!s_pending || !s_good) {
        return;
    }
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        s_pending = false;
        ESP_LOGW(TAG, "New firmware confirmed");
    } else {
        ESP_LOGE(TAG, "Confirming failed: %s", esp_err_to_name(err));
    }
}

static void timer_cb(void *)
{
    if (s_good) {
        LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(confirm));
    } else {
        ESP_LOGE(TAG, "New firmware not confirmed - rolling back to the previous one");
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
}

static void set_good(bool good, const char *why)
{
    const int s = good ? CONFIG_LK_OTA_TRIAL_S : CONFIG_LK_OTA_VALIDATE_TIMEOUT_S;
    esp_timer_stop(s_timer); /* an error only means that it was not running */
    s_good = good;
    ESP_ERROR_CHECK(esp_timer_start_once(s_timer, (uint64_t)s * 1000000ULL));
    ESP_LOGW(TAG, "New firmware on trial, %s: %s in %d s", why, good ? "confirmed" : "rollback", s);
}

void ota_validation_start()
{
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_PENDING_VERIFY) {
        return;
    }
    esp_timer_create_args_t a = {};
    a.callback = timer_cb;
    a.name = "ota_validate";
    ESP_ERROR_CHECK(esp_timer_create(&a, &s_timer));
    s_pending = true;
    set_good(false, "started");
}

void ota_on_event(const chip::DeviceLayer::ChipDeviceEvent *event)
{
    using namespace chip::DeviceLayer;
    if (event->Type == DeviceEventType::kOtaStateChanged && event->OtaStateChanged.newState == kOtaDownloadInProgress) {
        ESP_LOGI(TAG, "Download started, polling every %" PRIu32 " ms", k_download_poll_ms);
        LogErrorOnFailure(ConnectivityMgr().SetPollingInterval(chip::System::Clock::Milliseconds32(k_download_poll_ms)));
    }
    if (!s_pending) {
        return;
    }
    switch (event->Type) {
    case DeviceEventType::kServerReady:
        if (chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) {
            set_good(true, "not commissioned");
        }
        break;
    case DeviceEventType::kThreadConnectivityChange:
        if (event->ThreadConnectivityChange.Result == kConnectivity_Established) {
            set_good(true, "Thread connected");
        } else if (event->ThreadConnectivityChange.Result == kConnectivity_Lost) {
            set_good(false, "Thread lost");
        }
        break;
    default:
        break;
    }
}
