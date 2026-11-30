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

/* ---------- Lichterkette (Boost + Low-Side-PWM) ---------- */
esp_err_t light_driver_init();
/* Setzt den Sollzustand; die Hardware folgt nur, wenn der Akku es erlaubt. */
esp_err_t light_driver_set_power(bool on);
esp_err_t light_driver_set_level(uint8_t matter_level); /* 1..254 */
/* Uebernimmt OnOff/CurrentLevel aus dem Matter-Datenmodell (nach dem Start). */
esp_err_t light_driver_apply_from_matter(uint16_t endpoint_id);
/* Vom Akku-Modul: Kette sperren/freigeben (Tiefentladeschutz in Software). */
void light_driver_set_inhibit(bool inhibit);
bool light_driver_is_inhibited();
/* Vom Akku-Modul: maximale Helligkeit in % (100 = keine Begrenzung), weich ueberblendet. */
void light_driver_set_cap(uint8_t max_pct);
/* Identify: Kette blinkt bis Stop bzw. spielt einen TriggerEffect (Identify::EffectIdentifierEnum). */
void light_driver_identify_start();
void light_driver_identify_stop();
void light_driver_identify_effect(uint8_t effect_id);

/* ---------- OTA ---------- */
/* Nach einem OTA-Update: neue Firmware bestaetigen bzw. nach Timeout zurueckrollen. */
void ota_validation_start();
/* Aus dem Matter-Event-Callback: Thread verbunden bzw. Server bereit. */
void ota_validation_on_event(const chip::DeviceLayer::ChipDeviceEvent *event);

/* ---------- Taster ---------- */
esp_err_t button_init(uint16_t endpoint_id);

/* ---------- Akku / Power Source ---------- */
/* Fuegt den Power-Source-Cluster (Battery + Rechargeable) zum Endpunkt hinzu. */
esp_err_t battery_add_cluster(esp_matter::endpoint_t *endpoint);
/* Startet ADC und den periodischen Mess-Timer. Nach esp_matter::start() aufrufen. */
esp_err_t battery_start(uint16_t endpoint_id);
