/*
 * Matter battery driver for 4.5 V LED fairy lights, version 2 (board ledstrip2)
 * ESP32-H2, Matter over Thread as ICD (sleepy end device), device type "Dimmable Light" or
 * "Colour Temperature Light" (LK_COLOR_TEMPERATURE_LIGHT, for warm/cold white anti-parallel strips)
 * with Power Source cluster (battery voltage, charge level, charge state).
 *
 * Based on esp-matter examples/icd_app + examples/light
 *
 * OTA: Matter OTA requestor (provider e.g. Home Assistant Matter Server), rollback see ota.cpp.
 */
#include <esp_check.h>
#include <esp_err.h>
#include <esp_log.h>
#include <nvs_flash.h>
#if CONFIG_PM_ENABLE
#include <esp_pm.h>
#endif

#include <esp_matter.h>
#include <common_macros.h>
#include <app_priv.h>
#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#include <platform/ESP32/OpenthreadLauncher.h>
#endif
#include <app/server/CommissioningWindowManager.h>
#include <app/server/Server.h>
#include <app/clusters/power-source-server/power-source-server.h>

static const char *TAG = "app_main";

using namespace esp_matter;
using namespace esp_matter::attribute;
using namespace esp_matter::endpoint;
using namespace chip::app::Clusters;

static uint16_t s_light_endpoint = 0;
constexpr auto k_timeout_seconds = 300;
static constexpr uint32_t k_command_poll_ms = 50; /* average wait 25 ms; faster would not be visible */

/* Optional root endpoint data that Apple Home and Home Assistant use to identify and diagnose a device */
static esp_err_t add_root_diagnostics(node_t *node)
{
    endpoint_t *root = endpoint::get(node, 0);
    /* The value comes from the factory partition (LK2-001...) */
    if (!cluster::basic_information::attribute::create_serial_number(cluster::get(root, BasicInformation::Id),
                                                                     nullptr, 0)) {
        return ESP_FAIL;
    }
    cluster_t *general = cluster::get(root, GeneralDiagnostics::Id);
    if (!cluster::general_diagnostics::attribute::create_boot_reason(general, 0) ||
        !cluster::general_diagnostics::attribute::create_total_operational_hours(general, 0)) {
        return ESP_FAIL;
    }
    diag_provide_boot_reason();
    /* Thread counters: all four or none, any other mix aborts at start-up in esp-matter */
    namespace thread_diag = cluster::thread_network_diagnostics::feature;
    cluster_t *thread = cluster::get(root, ThreadNetworkDiagnostics::Id);
    ESP_RETURN_ON_ERROR(thread_diag::packet_counts::add(thread), TAG, "packet counts");
    ESP_RETURN_ON_ERROR(thread_diag::error_counts::add(thread), TAG, "error counts");
    ESP_RETURN_ON_ERROR(thread_diag::mle_counts::add(thread), TAG, "MLE counts");
    ESP_RETURN_ON_ERROR(thread_diag::mac_counts::add(thread), TAG, "MAC counts");
    return ESP_OK;
}

static void app_event_cb(const ChipDeviceEvent *event, intptr_t)
{
    ota_on_event(event);
    diag_on_event(event);
    switch (event->Type) {
    case chip::DeviceLayer::DeviceEventType::kCommissioningComplete:
        ESP_LOGI(TAG, "Commissioning complete");
        break;
    case chip::DeviceLayer::DeviceEventType::kFailSafeTimerExpired:
        ESP_LOGW(TAG, "Commissioning failed (fail-safe expired)");
        break;
    case chip::DeviceLayer::DeviceEventType::kFabricRemoved:
        if (chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) {
            auto &cwm = chip::Server::GetInstance().GetCommissioningWindowManager();
            if (!cwm.IsCommissioningWindowOpen()) {
                CHIP_ERROR err = cwm.OpenBasicCommissioningWindow(chip::System::Clock::Seconds16(k_timeout_seconds),
                                                                  chip::CommissioningWindowAdvertisement::kDnssdOnly);
                if (err != CHIP_NO_ERROR) {
                    ESP_LOGE(TAG, "Commissioning window: %" CHIP_ERROR_FORMAT, err.Format());
                }
            }
        }
        break;
    default:
        break;
    }
}

static esp_err_t app_identification_cb(identification::callback_type_t type, uint16_t endpoint_id, uint8_t effect_id,
                                       uint8_t effect_variant, void *)
{
    ESP_LOGI(TAG, "Identify: type %u effect %u", type, effect_id);
    if (endpoint_id != s_light_endpoint) {
        return ESP_OK;
    }
    switch (type) {
    case identification::START:
        light_driver_identify_start();
        break;
    case identification::STOP:
        light_driver_identify_stop();
        break;
    case identification::EFFECT:
        light_driver_identify_effect(effect_id);
        break;
    }
    return ESP_OK;
}

#if CONFIG_LK_COLOR_TEMPERATURE_LIGHT
/* 2700 K .. 6500 K; the real colour temperatures of the two halves depend on the strip */
static constexpr uint16_t k_mireds_cold = 153, k_mireds_warm = 370;

/* Colour temperature -> share of direction A */
static uint16_t mireds_to_mix(uint16_t mireds)
{
    if (mireds < k_mireds_cold) {
        mireds = k_mireds_cold;
    } else if (mireds > k_mireds_warm) {
        mireds = k_mireds_warm;
    }
    uint16_t warm = (uint16_t)((mireds - k_mireds_cold) * 1000u / (k_mireds_warm - k_mireds_cold));
#if CONFIG_LK_COLOR_TEMP_A_WARM
    return warm;
#else
    return (uint16_t)(1000 - warm);
#endif
}
#endif

/* After a command: a value from the slider of an app waits at the router until the board polls. In the ICD's active mode
 * that is every 200 ms; if the next value comes after the end of the fade, a step is visible. Nothing has to end the
 * faster polls: the ICD manager sets its own interval when the device goes idle, 5 s after the last message (as with the
 * download in ota.cpp, which a command slows down a little). So it must be active already; it is not after a press of a
 * button. With the strip off there is nothing to dim. */
static void poll_faster()
{
    using namespace chip;
    bool active = Server::GetInstance().GetICDManager().GetOperaionalState() == /* sic */
                  app::ICDManager::OperationalState::ActiveMode;
    if (active && light_driver_is_lit()) {
        LogErrorOnFailure(
            DeviceLayer::ConnectivityMgr().SetPollingInterval(System::Clock::Milliseconds32(k_command_poll_ms)));
    }
}

static esp_err_t app_attribute_update_cb(attribute::callback_type_t type, uint16_t endpoint_id, uint32_t cluster_id,
                                         uint32_t attribute_id, esp_matter_attr_val_t *val, void *)
{
    if (type != PRE_UPDATE || endpoint_id != s_light_endpoint) {
        return ESP_OK;
    }
    if (cluster_id == OnOff::Id && attribute_id == OnOff::Attributes::OnOff::Id) {
        if (val->val.b && light_driver_is_inhibited()) {
            ESP_LOGW(TAG, "Battery too low - refusing to switch on");
            return ESP_FAIL;
        }
        esp_err_t err = light_driver_set_power(val->val.b);
        poll_faster();
        return err;
    }
    if (cluster_id == LevelControl::Id && attribute_id == LevelControl::Attributes::CurrentLevel::Id) {
        esp_err_t err = light_driver_set_level(val->val.u8);
        poll_faster();
        return err;
    }
#if CONFIG_LK_COLOR_TEMPERATURE_LIGHT
    if (cluster_id == ColorControl::Id && attribute_id == ColorControl::Attributes::ColorTemperatureMireds::Id) {
        light_driver_set_mix(mireds_to_mix(val->val.u16));
        poll_faster();
    }
#endif
    return ESP_OK;
}

extern "C" void app_main()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    diag_init();

#if CONFIG_PM_ENABLE
    esp_pm_config_t pm_config = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
#if CONFIG_LK_CPU_MIN_FREQ_MHZ
        .min_freq_mhz = CONFIG_LK_CPU_MIN_FREQ_MHZ, /* clock scales down while nothing needs the full speed */
#else
        .min_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
#endif
#if CONFIG_FREERTOS_USE_TICKLESS_IDLE
        .light_sleep_enable = true
#endif
    };
    ESP_ERROR_CHECK(esp_pm_configure(&pm_config));
#endif

    ESP_ERROR_CHECK(light_driver_init());
    /* Charger limits and the first cell check as early as possible: before Matter starts, and before
     * the light state is restored (an empty cell blocks the strip). */
    battery_init();

    node::config_t node_config;
    node_t *node = node::create(&node_config, app_attribute_update_cb, app_identification_cb);
    ABORT_APP_ON_FAILURE(node != nullptr, ESP_LOGE(TAG, "Failed to create Matter node"));
    ABORT_APP_ON_FAILURE(add_root_diagnostics(node) == ESP_OK, ESP_LOGE(TAG, "Failed to add root diagnostics"));

#if CONFIG_LK_COLOR_TEMPERATURE_LIGHT
    color_temperature_light::config_t light_config;
    light_config.color_control.color_mode = (uint8_t)ColorControl::ColorModeEnum::kColorTemperatureMireds;
    light_config.color_control.enhanced_color_mode = (uint8_t)ColorControl::EnhancedColorModeEnum::kColorTemperatureMireds;
    light_config.color_control_color_temperature.color_temperature_mireds = k_mireds_warm;
    light_config.color_control_color_temperature.color_temp_physical_min_mireds = k_mireds_cold;
    light_config.color_control_color_temperature.color_temp_physical_max_mireds = k_mireds_warm;
    light_config.color_control_color_temperature.couple_color_temp_to_level_min_mireds = k_mireds_cold;
    light_config.color_control_color_temperature.start_up_color_temperature_mireds = nullable<uint16_t>(); /* previous */
#else
    dimmable_light::config_t light_config;
#endif
    light_config.on_off.on_off = false;
    light_config.on_off_lighting.start_up_on_off = nullable<uint8_t>(); /* null = restore previous state */
    light_config.level_control.current_level = nullable<uint8_t>(254);
    light_config.level_control.on_level = nullable<uint8_t>();
    light_config.level_control_lighting.start_up_current_level = nullable<uint8_t>();

#if CONFIG_LK_COLOR_TEMPERATURE_LIGHT
    endpoint_t *ep = color_temperature_light::create(node, &light_config, ENDPOINT_FLAG_NONE, nullptr);
#else
    endpoint_t *ep = dimmable_light::create(node, &light_config, ENDPOINT_FLAG_NONE, nullptr);
#endif
    ABORT_APP_ON_FAILURE(ep != nullptr, ESP_LOGE(TAG, "Failed to create light endpoint"));
    s_light_endpoint = endpoint::get_id(ep);

    /* Fade on On/Off commands: Matter couples OnOff to LevelControl and ramps CurrentLevel
     * up or down over OnOffTransitionTime (1/10 s). Without this attribute the SDK jumps to
     * the minimum level and back, which would cut the driver's fade-in short.
     * Controllers can change the value. */
    cluster::level_control::attribute::create_on_off_transition_time(cluster::get(ep, LevelControl::Id),
                                                                     CONFIG_LK_FADE_ON_MS / 100);

    /* Battery as Power Source on the light endpoint */
    ABORT_APP_ON_FAILURE(battery_add_cluster(ep) == ESP_OK, ESP_LOGE(TAG, "Failed to add Power Source cluster"));
    /* An endpoint with a Power Source cluster must also list the Power Source device type
     * (Matter spec, device library); without it the endpoint was only a Dimmable Light. */
    ABORT_APP_ON_FAILURE(endpoint::add_device_type(ep, endpoint::power_source::get_device_type_id(),
                                                   endpoint::power_source::get_device_type_version()) == ESP_OK,
                         ESP_LOGE(TAG, "Failed to add Power Source device type"));

    /* Dimming causes many writes: persist to NVS deferred */
    attribute::set_deferred_persistence(
        attribute::get(s_light_endpoint, LevelControl::Id, LevelControl::Attributes::CurrentLevel::Id));

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
    esp_openthread_platform_config_t ot_config = {
        .radio_config = ESP_OPENTHREAD_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_OPENTHREAD_DEFAULT_HOST_CONFIG(),
        .port_config = ESP_OPENTHREAD_DEFAULT_PORT_CONFIG(),
    };
    set_openthread_platform_config(&ot_config);
#endif

    /* After an OTA update: start the trial run before any events arrive */
    ota_validation_start();

    err = esp_matter::start(app_event_cb);
    ABORT_APP_ON_FAILURE(err == ESP_OK, ESP_LOGE(TAG, "Matter start failed: %d", err));

    {
        /* PowerSource.EndpointList: the battery powers the whole node (root and light endpoint).
         * esp-matter keeps this list in the PowerSourceServer, not as a stored attribute; the
         * server copies the span. Must run after esp_matter::start (server init). */
        lock::ScopedChipStackLock lock(portMAX_DELAY);
        chip::EndpointId powered[] = {0, s_light_endpoint};
        CHIP_ERROR e = chip::app::Clusters::PowerSourceServer::Instance().SetEndpointList(
            s_light_endpoint, chip::Span<chip::EndpointId>(powered));
        if (e != CHIP_NO_ERROR) {
            ESP_LOGW(TAG, "Setting PowerSource.EndpointList failed: %" CHIP_ERROR_FORMAT, e.Format());
        }
    }

    button_init(s_light_endpoint); /* restores the mode of an anti-parallel strip */
    {
        lock::ScopedChipStackLock lock(portMAX_DELAY);
#if CONFIG_LK_COLOR_TEMPERATURE_LIGHT
        esp_matter_attr_val_t ct = {};
        if (attribute::get_val(s_light_endpoint, ColorControl::Id, ColorControl::Attributes::ColorTemperatureMireds::Id,
                               &ct) == ESP_OK) {
            light_driver_set_mix(mireds_to_mix(ct.val.u16));
        }
#endif
        light_driver_apply_from_matter(s_light_endpoint);
    }
    battery_start(s_light_endpoint);
    nfc_update();

    ESP_LOGI(TAG, "Fairy light ready (endpoint %u)", s_light_endpoint);
}
