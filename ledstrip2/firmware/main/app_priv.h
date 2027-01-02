#pragma once

#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_err.h>
#include <esp_matter.h>
#include <stddef.h>
#include <stdint.h>

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#include "esp_openthread_types.h"
#define ESP_OPENTHREAD_DEFAULT_RADIO_CONFIG()   { .radio_mode = RADIO_MODE_NATIVE, }
#define ESP_OPENTHREAD_DEFAULT_HOST_CONFIG()    { .host_connection_mode = HOST_CONNECTION_MODE_NONE, }
#define ESP_OPENTHREAD_DEFAULT_PORT_CONFIG()    \
    { .storage_partition_name = "nvs", .netif_queue_size = 10, .task_queue_size = 10, }
#endif

/* ---------- I2C bus (i2c_bus.cpp) ---------- */
typedef enum { I2C_DEV_CHARGER = 0, I2C_DEV_GAUGE, I2C_DEV_DAC, I2C_DEV_NFC, I2C_DEV_COUNT } i2c_dev_t;
esp_err_t i2c_bus_init();
void i2c_bus_lock();   /* keeps every other task off the bus until i2c_bus_unlock(); may be nested */
void i2c_bus_unlock();
bool i2c_probe(i2c_dev_t dev);
esp_err_t i2c_write(i2c_dev_t dev, const uint8_t *data, size_t len);
esp_err_t i2c_read_reg(i2c_dev_t dev, uint8_t reg, uint8_t *data, size_t len);
esp_err_t i2c_read_raw(i2c_dev_t dev, uint8_t *data, size_t len); /* read without a register address */
esp_err_t i2c_write8(i2c_dev_t dev, uint8_t reg, uint8_t val);
esp_err_t i2c_read8(i2c_dev_t dev, uint8_t reg, uint8_t *val);
esp_err_t i2c_update8(i2c_dev_t dev, uint8_t reg, uint8_t mask, uint8_t val);
esp_err_t i2c_write16(i2c_dev_t dev, uint8_t reg, uint16_t val);
esp_err_t i2c_read16(i2c_dev_t dev, uint8_t reg, uint16_t *val);
esp_err_t i2c_update16(i2c_dev_t dev, uint8_t reg, uint16_t mask, uint16_t val);

/* ---------- Charger BQ25628E (charger.cpp) ---------- */
typedef enum { CHARGE_OFF = 0, CHARGE_PRE = 1, CHARGE_FAST = 2, CHARGE_DONE = 3 } charger_phase_t;
typedef struct {
    bool usb;                /* input power good */
    charger_phase_t charge;
    uint8_t fault;           /* fault bits of register 0x1F, 0 = none */
    uint8_t ntc_fault;       /* 0 = normal, 1 = cold, 2 = hot, 4 = warm (no charging), 7 = no bias */
    bool thermal_regulation;
    bool input_limited;      /* input voltage or current limit active */
    int vbat_mv, vsys_mv, vbus_mv, charge_ma, input_limit_ma; /* only with convert = true */
} charger_status_t;
esp_err_t charger_init();
bool charger_present();
/* Writes charge current, charge voltage, termination and input limit, then disables the watchdog. */
esp_err_t charger_apply(uint32_t input_limit_ma);
/* convert = true also runs the chip's ADC once (blocks for about 100 ms, up to 400 ms). Otherwise only the
 * cell voltage is converted, and only to confirm a finished charge. */
esp_err_t charger_read(charger_status_t *st, bool convert);
bool charger_usb_present();
/* Charge to LK_CHARGE_FULL_MV instead of LK_CHARGE_MV; takes effect with the next charger_apply(). */
void charger_set_full_charge(bool full);
bool charger_full_charge();

/* ---------- USB-C source current from the CC lines (usbc.cpp) ---------- */
void usbc_init();          /* after light_driver_init(): uses its ADC functions */
uint32_t usbc_source_ma(); /* blocks for 60 ms */

/* ---------- Fuel gauge MAX17260 (gauge.cpp) ---------- */
typedef struct {
    bool valid;
    int mv, ma, avg_ma;      /* current: positive = charging */
    int soc_x10;             /* 0..1000 */
    int remaining_mah, full_mah, temp_c, cycles_x100;
    uint32_t tte_s, ttf_s;   /* 0 = unknown */
} gauge_data_t;
bool gauge_init();
bool gauge_read(gauge_data_t *d);
uint32_t gauge_time_at_rate_s(uint32_t discharge_ma);

/* ---------- LED strip (light_driver.cpp) ---------- */
esp_err_t light_driver_init();
adc_cali_handle_t light_driver_adc_cali(adc_channel_t ch, adc_atten_t atten);
/* one conversion in mV, safe from any task after light_driver_init(), for usbc.cpp */
int light_driver_adc_mv(adc_channel_t ch, adc_atten_t atten, adc_cali_handle_t cali);
/* Sets the target state; the hardware only follows if the battery allows it. */
esp_err_t light_driver_set_power(bool on);
esp_err_t light_driver_set_level(uint8_t matter_level); /* 1..254 */
/* Share of direction A in an anti-parallel strip, 0..1000 (colour temperature or mode button). */
void light_driver_set_mix(uint16_t a_permille);
uint16_t light_driver_get_mix();
/* Applies OnOff/CurrentLevel from the Matter data model (after startup). */
esp_err_t light_driver_apply_from_matter(uint16_t endpoint_id);
/* From the battery module: block/unblock the strip (software deep-discharge protection). */
void light_driver_set_inhibit(bool inhibit);
bool light_driver_is_inhibited();
/* From the battery module: maximum brightness in % (100 = no cap), faded smoothly. */
void light_driver_set_cap(uint8_t max_pct);
/* true while the strip is lit or about to be. Only from the Matter thread. */
bool light_driver_is_lit();
/* Strip current as a share of the current at full brightness, in per mille; 0 = off. */
uint32_t light_driver_load_permille();
/* Current at full brightness (mA). adjust: one 5 % step up (+1) or down (-1) within 10 mA..LK_STRIP_LIMIT_MA,
 * returns the new value; the strip shows full brightness from the first step on. save: back to the set level,
 * value kept in NVS (call once the buttons are released). */
int light_driver_get_max_ma();
int light_driver_adjust_max(int dir);
void light_driver_save_max();
/* Last measured strip voltage and current, and what the polarity test found. */
typedef enum { STRIP_UNKNOWN = 0, STRIP_DIR_A = 1, STRIP_DIR_B = 2, STRIP_ANTIPARALLEL = 3, STRIP_OPEN = 4, STRIP_SHORT = 5 } strip_kind_t;
void light_driver_get_status(int *vled_mv, int *strip_ma, strip_kind_t *kind);
/* Identify: strip blinks until stopped, or plays a TriggerEffect (Identify::EffectIdentifierEnum). */
void light_driver_identify_start();
void light_driver_identify_stop();
void light_driver_identify_effect(uint8_t effect_id);

/* ---------- NFC tag NT3H2111 (nfc.cpp) ---------- */
/* Writes the Matter onboarding payload to the tag if it is not there yet. Call after esp_matter::start(). */
void nfc_update();

/* ---------- OTA ---------- */
void ota_validation_start();
void ota_on_event(const chip::DeviceLayer::ChipDeviceEvent *event);

/* ---------- Buttons ---------- */
esp_err_t button_init(uint16_t endpoint_id);

/* ---------- Battery / Power Source ---------- */
esp_err_t battery_add_cluster(esp_matter::endpoint_t *endpoint);
/* Sets up charger, gauge and the CC measurement and checks the cell once (blocks the strip if it is empty).
 * Call before the light state is restored (light_driver_apply_from_matter). */
esp_err_t battery_init();
/* Starts the measurement task. Call after esp_matter::start() and battery_init(). */
esp_err_t battery_start(uint16_t endpoint_id);
/* From the light driver: the load changed -> measure again soon (debounced). */
void battery_notify_load_change();
/* From the mode button: toggle "charge to 100 %" (until the next unplug). Returns the new state. */
bool battery_toggle_full_charge();

/* Reset reasons, Thread detaches and previous uptime in RTC memory (diag.cpp) */
void diag_init();
/* Maps crash and watchdog resets to Matter's BootReason. Call before esp_matter::start(). */
void diag_provide_boot_reason();
void diag_on_event(const chip::DeviceLayer::ChipDeviceEvent *event);
