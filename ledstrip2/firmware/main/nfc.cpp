/*
 * NFC tag NXP NT3H2111 (NTAG I2C plus 1k, datasheet NT3H2111_2211 rev. 3.6) with a stick-on coil.
 * The tag carries the Matter onboarding payload as an NFC Forum Type 2 tag: one NDEF message with one URI
 * record without prefix, content "MT:..." as in the QR code (same as the SDK's ShareQRCodeOverNFC()). A phone
 * reads it with field power alone, so the chip is supplied from a GPIO only while this file talks to it
 * (195 uA typ. with VCC present). The payload comes from the device's own commissioning data at run time;
 * it is compared first and written only if it differs (EEPROM). It is never logged.
 * Errata ES_NT3H2111_2211 rev. 4.1, 3 "SCL and SDA glitch": the chip pulls both bus lines low for a moment
 * when VCC comes up, which other devices can take for a start condition. Recommended: no communication with
 * them during the start-up and ignore pulses for 1 ms. So VCC is switched on with the bus locked.
 *
 * I2C (address 0x55): blocks of 16 bytes. Read = block address, stop, then 16 bytes (no repeated start: the
 * chip can take one as a soft reset). Write = block address + 16 bytes, then about 4 ms programming time.
 * Block 0 holds the I2C address in byte 0 (reads back as 0x04, must be written as 0xAA to keep 0x55), the
 * lock bytes in 10..11 and the capability container in 12..15; the NDEF data starts in block 1.
 */
#include <string.h>

#include <driver/gpio.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <setup_payload/OnboardingCodesUtil.h>
#include <setup_payload/QRCodeSetupPayloadGenerator.h>

#include <app_priv.h>

#if CONFIG_LK_NFC_TAG

static const char *TAG = "nfc";
static constexpr size_t k_block = 16;
static constexpr uint8_t k_cc[4] = {0xE1, 0x10, 0x6D, 0x00}; /* datasheet table 8: NDEF, version 1.0, 1k, read/write */

static esp_err_t read_block(uint8_t addr, uint8_t *data)
{
    esp_err_t err = i2c_write(I2C_DEV_NFC, &addr, 1);
    return err == ESP_OK ? i2c_read_raw(I2C_DEV_NFC, data, k_block) : err;
}

static esp_err_t write_block(uint8_t addr, const uint8_t *data)
{
    uint8_t b[1 + k_block];
    b[0] = addr;
    memcpy(b + 1, data, k_block);
    esp_err_t err = i2c_write(I2C_DEV_NFC, b, sizeof(b));
    vTaskDelay(pdMS_TO_TICKS(10) + 1); /* EEPROM programming time ~4 ms */
    return err;
}

/* Returns the number of blocks written, or -1 on a bus error */
static int store(const char *uri, size_t n)
{
    /* NDEF message TLV: 03 len | D1 01 n+1 'U' 00 uri | FE */
    uint8_t msg[8 + 120 + k_block] = {};
    if (n == 0 || n > 120) {
        return -1;
    }
    size_t len = 0;
    msg[len++] = 0x03;
    msg[len++] = (uint8_t)(n + 5);
    msg[len++] = 0xD1; /* MB, ME, SR, TNF = well known */
    msg[len++] = 0x01;
    msg[len++] = (uint8_t)(n + 1);
    msg[len++] = 'U';
    msg[len++] = 0x00; /* no URI prefix */
    memcpy(msg + len, uri, n);
    len += n;
    msg[len++] = 0xFE;

    int written = 0;
    uint8_t cur[k_block];
    for (size_t off = 0, blk = 1; off < len; off += k_block, blk++) {
        if (read_block((uint8_t)blk, cur) != ESP_OK) {
            return -1;
        }
        if (memcmp(cur, msg + off, k_block) != 0) {
            if (write_block((uint8_t)blk, msg + off) != ESP_OK) {
                return -1;
            }
            written++;
        }
    }
    /* Capability container last: a new chip has 00 00 00 00 there and is no NDEF tag until it is set */
    if (read_block(0, cur) != ESP_OK) {
        return -1;
    }
    if (memcmp(cur + 12, k_cc, sizeof(k_cc)) != 0) {
        cur[0] = 0xAA; /* I2C address byte: keeps 0x55 */
        memcpy(cur + 12, k_cc, sizeof(k_cc));
        if (write_block(0, cur) != ESP_OK) {
            return -1;
        }
        written++;
    }
    return written;
}

void nfc_update()
{
    char qr[chip::QRCodeBasicSetupPayloadGenerator::kMaxQRCodeBase38RepresentationLength + 1] = {};
    size_t n = 0;
    {
        esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
        chip::MutableCharSpan span(qr, sizeof(qr) - 1);
        if (GetQRCode(span, chip::RendezvousInformationFlags(chip::RendezvousInformationFlag::kBLE)) != CHIP_NO_ERROR) {
            ESP_LOGW(TAG, "No onboarding payload");
            return;
        }
        n = span.size();
    }

    esp_pm_lock_handle_t pm = nullptr;
#if CONFIG_PM_ENABLE
    if (esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "nfc", &pm) == ESP_OK) {
        esp_pm_lock_acquire(pm);
    }
#endif
    const gpio_num_t vcc = (gpio_num_t)CONFIG_LK_GPIO_NFC_VCC;
    i2c_bus_lock(); /* waits for a running transfer of another task, then keeps the bus quiet */
    gpio_set_level(vcc, 1);
    gpio_set_direction(vcc, GPIO_MODE_OUTPUT);
    esp_rom_delay_us(3000); /* errata: 1 ms; the rise time of VCC behind the pin is not specified */
    i2c_bus_unlock();
    int result = -1;
    for (int i = 0; i < 5 && result < 0; i++) { /* the start-up time after VCC is not in the datasheet */
        vTaskDelay(pdMS_TO_TICKS(20));
        if (i2c_probe(I2C_DEV_NFC)) {
            result = store(qr, n);
        }
    }
    /* Off = high impedance, not low: should the chip's bus pins clamp to VCC, a low pin would load the bus */
    gpio_set_direction(vcc, GPIO_MODE_DISABLE);
    if (pm) {
        esp_pm_lock_release(pm);
        esp_pm_lock_delete(pm);
    }
    memset(qr, 0, sizeof(qr));
    if (result < 0) {
        ESP_LOGW(TAG, "Tag does not answer or write failed");
    } else {
        ESP_LOGI(TAG, "Tag %s (%d blocks written)", result ? "updated" : "up to date", result);
    }
}

#else
void nfc_update() {}
#endif
