#pragma once

#include <esp_err.h>
#include <esp_matter.h>
#include <stdint.h>

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#include "esp_openthread_types.h"
#define ESP_OPENTHREAD_DEFAULT_RADIO_CONFIG()   { .radio_mode = RADIO_MODE_NATIVE, }
#define ESP_OPENTHREAD_DEFAULT_HOST_CONFIG()    { .host_connection_mode = HOST_CONNECTION_MODE_NONE, }
#define ESP_OPENTHREAD_DEFAULT_PORT_CONFIG()    \
    { .storage_partition_name = "nvs", .netif_queue_size = 10, .task_queue_size = 10, }
#endif

/* ---------- Fairy light chain (boost + low-side PWM) ---------- */
esp_err_t light_driver_init();
/* Sets the target state; the hardware only follows if the battery allows it. */
esp_err_t light_driver_set_power(bool on);
esp_err_t light_driver_set_level(uint8_t matter_level); /* 1..254 */
/* Applies OnOff/CurrentLevel from the Matter data model (after startup). */
esp_err_t light_driver_apply_from_matter(uint16_t endpoint_id);
/* From the battery module: block/unblock the chain (software deep-discharge protection). */
void light_driver_set_inhibit(bool inhibit);
bool light_driver_is_inhibited();
/* From the battery module: maximum brightness in % (100 = no cap), faded smoothly. */
void light_driver_set_cap(uint8_t max_pct);
/* Average share of time the chain draws current (PWM duty), in millionths; 0 = off. */
uint32_t light_driver_load_ppm();
/* The chain is blinking: the voltage changes with every blink. */
bool light_driver_is_identifying();
/* Identify: chain blinks until stopped, or plays a TriggerEffect (Identify::EffectIdentifierEnum). */
void light_driver_identify_start();
void light_driver_identify_stop();
void light_driver_identify_effect(uint8_t effect_id);

/* ---------- OTA ---------- */
/* After an OTA update: confirm the new firmware, or roll back after a timeout. */
void ota_validation_start();
/* From the Matter event callback: trial of a new firmware, faster polling during a download. */
void ota_on_event(const chip::DeviceLayer::ChipDeviceEvent *event);

/* ---------- Button ---------- */
esp_err_t button_init(uint16_t endpoint_id);

/* ---------- Battery / Power Source ---------- */
/* Adds the Power Source cluster (Battery + Rechargeable) to the endpoint. */
esp_err_t battery_add_cluster(esp_matter::endpoint_t *endpoint);
/* Sets up the ADC and checks the battery once (blocks the chain if it is empty).
 * Call before the light state is restored (light_driver_apply_from_matter). */
esp_err_t battery_init();
/* Starts the periodic measurement timer. Call after esp_matter::start() and battery_init(). */
esp_err_t battery_start(uint16_t endpoint_id);
/* From the light driver, after every change of the duty that takes fade_ms, and at the end of Identify: closes the
 * charge account of the previous duty (learning the chain current) and measures again once the fade is over
 * (debounced; until then voltage and load do not belong together). Runs in the Matter thread. */
void battery_notify_load_change(uint32_t fade_ms);
/* From the light driver, just before the boost switches on from fully off: the unloaded Vbat
 * for learning the battery path resistance. Runs in the Matter thread. */
void battery_notify_switch_on();

/* Reset reasons, Thread detaches and previous uptime in RTC memory (diag.cpp) */
void diag_init();
/* Maps crash and watchdog resets to Matter's BootReason. Call before esp_matter::start(). */
void diag_provide_boot_reason();
void diag_on_event(const chip::DeviceLayer::ChipDeviceEvent *event);
