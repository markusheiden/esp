/*
 * USB-C configuration channel detector TI TUSB320LI (registers: datasheet SLLSEP2D, CSR table).
 * It tells how much current the source advertises (default / 1.5 A / 3 A). The board enables the
 * chip only while VBUS is present (about 150 ms after plugging in); otherwise it does not answer.
 */
#include <esp_log.h>

#include <app_priv.h>

static const char *TAG = "usbc";

/* Advertised current in mA; 0 = nothing attached or the detector does not answer */
uint32_t usbc_source_ma()
{
    uint8_t r8 = 0, r9 = 0;
    if (i2c_read8(I2C_DEV_USBC, 0x09, &r9) != ESP_OK || i2c_read8(I2C_DEV_USBC, 0x08, &r8) != ESP_OK) {
        return 0;
    }
    if (r9 & 0x10) {
        /* INTERRUPT_STATUS: write 1 to clear, this releases INT_N */
        i2c_write8(I2C_DEV_USBC, 0x09, r9);
    }
    if (((r9 >> 6) & 0x03) != 0x02) { /* ATTACHED_STATE: 10 = attached as sink */
        return 0;
    }
    switch ((r8 >> 4) & 0x03) { /* CURRENT_MODE_DETECT */
    case 0x01:
        return 1500;
    case 0x03:
        return 3000;
    case 0x02: /* charge through accessory */
        return 500;
    default:
        return CONFIG_LK_INPUT_LIMIT_DEFAULT_MA;
    }
}

void usbc_log_id()
{
    uint8_t id[8] = {};
    if (i2c_read_reg(I2C_DEV_USBC, 0x00, id, sizeof(id)) == ESP_OK) {
        /* reads "TUSB320" backwards from address 0x07 down to 0x00 */
        ESP_LOGI(TAG, "Detector id %c%c%c%c%c%c%c", id[7], id[6], id[5], id[4], id[3], id[2], id[1]);
    } else {
        ESP_LOGI(TAG, "Detector off (no VBUS)");
    }
}
