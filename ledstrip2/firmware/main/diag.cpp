/*
 * Diagnostics that survive a reset (not a power loss): reset reasons, Thread detaches and the uptime
 * of the previous run, kept in RTC memory (RTC_NOINIT). Printed at startup. Opening the serial port
 * resets the chip, so the log only shows what happened before; the reset reason of the run that just
 * ended (e.g. brownout or panic on battery) is in the "previous" list.
 */
#include <esp_attr.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <inttypes.h>
#include <string.h>

#include <esp_matter.h>
#include <platform/DiagnosticDataProvider.h>
#include <platform/ESP32/DiagnosticDataProviderImpl.h>
#include <esp_openthread.h>
#include <esp_openthread_lock.h>
#include <openthread/thread.h>
#include <app_priv.h>

static const char *TAG = "diag";

static constexpr uint32_t k_magic = 0x4c4b4431; /* "LKD1" */
static constexpr int k_reasons = 8;

struct diag_t {
    uint32_t magic;
    uint32_t boots;
    uint8_t reasons[k_reasons]; /* esp_reset_reason_t, newest first */
    uint32_t uptime_s;          /* uptime of the current run, updated every 10 s */
    uint32_t prev_uptime_s;
    uint32_t detaches;          /* Thread child -> detached in the current run */
    uint32_t prev_detaches;
    uint32_t last_detach_s;
    uint32_t prev_last_detach_s;
};

static RTC_NOINIT_ATTR diag_t s_diag;
static esp_timer_handle_t s_timer = nullptr;
static bool s_was_attached = false;

static const char *reason_str(uint8_t r)
{
    switch (r) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "external pin";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "PANIC";
    case ESP_RST_INT_WDT: return "INT WDT";
    case ESP_RST_TASK_WDT: return "TASK WDT";
    case ESP_RST_WDT: return "WDT";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SDIO: return "SDIO";
    case ESP_RST_USB: return "USB";
    case ESP_RST_JTAG: return "JTAG";
    case ESP_RST_EFUSE: return "efuse";
    case ESP_RST_PWR_GLITCH: return "POWER GLITCH";
    case ESP_RST_CPU_LOCKUP: return "CPU LOCKUP";
    default: return "unknown";
    }
}

/* GeneralDiagnostics.BootReason: the SDK reports power-on, brownout, software, interrupt watchdog and OTA
 * itself and everything else as "unspecified"; add the cases that point to a fault. */
class BootReasonProvider : public chip::DeviceLayer::DiagnosticDataProviderImpl {
public:
    CHIP_ERROR GetBootReason(chip::DeviceLayer::BootReasonType &reason) override
    {
        using chip::DeviceLayer::BootReasonType;
        ReturnErrorOnFailure(DiagnosticDataProviderImpl::GetBootReason(reason));
        if (reason != BootReasonType::kUnspecified) {
            return CHIP_NO_ERROR;
        }
        switch (esp_reset_reason()) {
        case ESP_RST_TASK_WDT:
            reason = BootReasonType::kSoftwareWatchdogReset;
            break;
        case ESP_RST_WDT:
            reason = BootReasonType::kHardwareWatchdogReset;
            break;
        case ESP_RST_PWR_GLITCH:
            reason = BootReasonType::kBrownOutReset;
            break;
        case ESP_RST_PANIC: /* Matter has no value for a crash */
        case ESP_RST_CPU_LOCKUP:
            reason = BootReasonType::kSoftwareReset;
            break;
        default:
            break;
        }
        return CHIP_NO_ERROR;
    }
};

void diag_provide_boot_reason()
{
    static BootReasonProvider s_provider;
    chip::DeviceLayer::SetDiagnosticDataProvider(&s_provider);
}

static void tick(void *)
{
    s_diag.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
}

void diag_init()
{
    esp_reset_reason_t r = esp_reset_reason();
    if (s_diag.magic != k_magic || r == ESP_RST_POWERON) {
        memset(&s_diag, 0, sizeof(s_diag));
        s_diag.magic = k_magic;
    }
    s_diag.boots++;
    memmove(&s_diag.reasons[1], &s_diag.reasons[0], k_reasons - 1);
    s_diag.reasons[0] = (uint8_t)r;
    s_diag.prev_uptime_s = s_diag.uptime_s;
    s_diag.prev_detaches = s_diag.detaches;
    s_diag.prev_last_detach_s = s_diag.last_detach_s;
    s_diag.uptime_s = 0;
    s_diag.detaches = 0;
    s_diag.last_detach_s = 0;

    char buf[160];
    int n = 0;
    for (int i = 0; i < k_reasons && i < (int)s_diag.boots; i++) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s%s", i ? ", " : "", reason_str(s_diag.reasons[i]));
    }
    ESP_LOGW(TAG, "Boot %" PRIu32 " since power-on; reset reasons (newest first): %s", s_diag.boots, buf);
    if (s_diag.boots > 1) {
        ESP_LOGW(TAG, "Previous run: uptime %" PRIu32 " s, Thread detaches %" PRIu32 " (last at %" PRIu32 " s)",
                 s_diag.prev_uptime_s, s_diag.prev_detaches, s_diag.prev_last_detach_s);
    }

    esp_timer_create_args_t args = {};
    args.callback = tick;
    args.name = "diag";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_timer, 10 * 1000000ULL));
}

void diag_on_event(const ChipDeviceEvent *event)
{
    if (event->Type != chip::DeviceLayer::DeviceEventType::kThreadStateChange) {
        return;
    }
    esp_openthread_lock_acquire(portMAX_DELAY);
    otDeviceRole role = otThreadGetDeviceRole(esp_openthread_get_instance());
    esp_openthread_lock_release();
    bool attached = role == OT_DEVICE_ROLE_CHILD || role == OT_DEVICE_ROLE_ROUTER || role == OT_DEVICE_ROLE_LEADER;
    if (s_was_attached && !attached) {
        s_diag.detaches++;
        s_diag.last_detach_s = (uint32_t)(esp_timer_get_time() / 1000000);
        ESP_LOGW(TAG, "Thread detached (%" PRIu32 " in this run)", s_diag.detaches);
    }
    s_was_attached = attached;
}
