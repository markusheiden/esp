/*
 * Charger with power path TI BQ25895 (register map: datasheet SLUSC88C, section 8.4).
 *
 * Cell limits must hold without the ESP: after power-on reset and after a watchdog timeout the
 * chip runs on its defaults (2.048 A, 4.208 V), and the watchdog resets all registers except the
 * input current limit. Therefore charger_apply() writes charge current, charge voltage and
 * termination current, then disables the watchdog, so the values survive an ESP hang and light
 * sleep. It is called at every start, at every interrupt and at every battery measurement.
 * D+/D- are not connected: the chip's own source detection is switched off and the input limit
 * comes from the CC lines (usbc.cpp). The ILIM resistor caps the input at 2.96 A in hardware.
 */
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <app_priv.h>

static const char *TAG = "charger";
static bool s_present = false;
static bool s_full_charge = false; /* charge to LK_CHARGE_FULL_MV instead of LK_CHARGE_MV */

enum : uint8_t {
    REG00 = 0x00, /* EN_HIZ 7, EN_ILIM 6, IINLIM[5:0] 50 mA, offset 100 mA */
    REG02 = 0x02, /* CONV_START 7, CONV_RATE 6, ICO_EN 4, HVDCP_EN 3, MAXC_EN 2, FORCE_DPDM 1, AUTO_DPDM_EN 0 */
    REG03 = 0x03, /* WD_RST 6, OTG_CONFIG 5, CHG_CONFIG 4, SYS_MIN[3:1] */
    REG04 = 0x04, /* EN_PUMPX 7, ICHG[6:0] 64 mA */
    REG05 = 0x05, /* IPRECHG[7:4] 64 mA + 64, ITERM[3:0] 64 mA + 64 */
    REG06 = 0x06, /* VREG[7:2] 16 mV + 3840, BATLOWV 1, VRECHG 0 */
    REG07 = 0x07, /* EN_TERM 7, STAT_DIS 6, WATCHDOG[5:4], EN_TIMER 3, CHG_TIMER[2:1] */
    REG0B = 0x0B, /* VBUS_STAT[7:5], CHRG_STAT[4:3], PG_STAT 2, VSYS_STAT 0 */
    REG0C = 0x0C, /* WATCHDOG_FAULT 7, BOOST_FAULT 6, CHRG_FAULT[5:4], BAT_FAULT 3, NTC_FAULT[2:0] */
    REG0E = 0x0E, /* THERM_STAT 7, BATV[6:0] 20 mV + 2304 */
    REG0F = 0x0F, /* SYSV[6:0] 20 mV + 2304 */
    REG11 = 0x11, /* VBUS_GD 7, VBUSV[6:0] 100 mV + 2600 */
    REG12 = 0x12, /* ICHGR[6:0] 50 mA */
    REG13 = 0x13, /* VDPM_STAT 7, IDPM_STAT 6, IDPM_LIM[5:0] */
    REG14 = 0x14, /* REG_RST 7, PN[5:3] */
};

static uint8_t clamp_u8(int v, int lo, int hi)
{
    return (uint8_t)(v < lo ? lo : v > hi ? hi : v);
}

bool charger_present()
{
    return s_present;
}

void charger_set_full_charge(bool full)
{
    if (full != s_full_charge) {
        ESP_LOGI(TAG, "Charge target %d mV", full ? CONFIG_LK_CHARGE_FULL_MV : CONFIG_LK_CHARGE_MV);
    }
    s_full_charge = full;
}

bool charger_full_charge()
{
    return s_full_charge;
}

esp_err_t charger_apply(uint32_t input_limit_ma)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    int mv = s_full_charge ? CONFIG_LK_CHARGE_FULL_MV : CONFIG_LK_CHARGE_MV;
    uint8_t ichg = clamp_u8(CONFIG_LK_CHARGE_MA / 64, 1, 0x4F);
    uint8_t vreg = clamp_u8((mv - 3840) / 16, 0, 23); /* never above 4.208 V */
    uint8_t iterm = clamp_u8((CONFIG_LK_CHARGE_TERM_MA - 64) / 64, 0, 15);
    uint8_t iin = clamp_u8(((int)input_limit_ma - 100) / 50, 0, 0x3F);
    esp_err_t err = ESP_OK;
    /* limits first, watchdog last */
    err |= i2c_update8(I2C_DEV_CHARGER, REG04, 0xFF, ichg);                 /* EN_PUMPX off */
    err |= i2c_update8(I2C_DEV_CHARGER, REG06, 0xFC, (uint8_t)(vreg << 2)); /* BATLOWV, VRECHG unchanged */
    err |= i2c_update8(I2C_DEV_CHARGER, REG05, 0x0F, iterm);
    err |= i2c_update8(I2C_DEV_CHARGER, REG02, 0x1F, 0x00); /* no ICO, HVDCP, MaxCharge, D+/D- detection */
    err |= i2c_update8(I2C_DEV_CHARGER, REG03, 0x30, 0x10); /* OTG off, charging on */
    err |= i2c_update8(I2C_DEV_CHARGER, REG00, 0xFF, (uint8_t)(0x40 | iin)); /* no HIZ, ILIM pin active */
    err |= i2c_update8(I2C_DEV_CHARGER, REG07, 0x30, 0x00); /* watchdog off: settings persist */
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "apply failed");
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t charger_read(charger_status_t *st, bool convert)
{
    *st = {};
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t b = 0, f = 0;
    if (i2c_read8(I2C_DEV_CHARGER, REG0B, &b) != ESP_OK) {
        return ESP_FAIL;
    }
    /* the first read returns the latched faults, the second one the current state */
    i2c_read8(I2C_DEV_CHARGER, REG0C, &f);
    uint8_t latched = f;
    i2c_read8(I2C_DEV_CHARGER, REG0C, &f);
    st->usb = (b & 0x04) != 0;
    st->charge = (charger_phase_t)((b >> 3) & 0x03);
    st->fault = f;
    st->ntc_fault = f & 0x07;
    if (latched && latched != f) {
        ESP_LOGW(TAG, "Fault (latched) 0x%02x", latched);
    }
    /* one-shot conversion of the chip's ADC; takes up to 1 s */
    if (convert && i2c_update8(I2C_DEV_CHARGER, REG02, 0x80, 0x80) == ESP_OK) {
        for (int i = 0; i < 12; i++) {
            vTaskDelay(pdMS_TO_TICKS(100));
            uint8_t c = 0;
            if (i2c_read8(I2C_DEV_CHARGER, REG02, &c) != ESP_OK || !(c & 0x80)) {
                break;
            }
        }
        uint8_t v = 0;
        if (i2c_read8(I2C_DEV_CHARGER, REG0E, &v) == ESP_OK) {
            st->vbat_mv = 2304 + (v & 0x7F) * 20;
            st->thermal_regulation = (v & 0x80) != 0;
        }
        if (i2c_read8(I2C_DEV_CHARGER, REG0F, &v) == ESP_OK) {
            st->vsys_mv = 2304 + (v & 0x7F) * 20;
        }
        if (i2c_read8(I2C_DEV_CHARGER, REG11, &v) == ESP_OK) {
            st->vbus_mv = (v & 0x80) ? 2600 + (v & 0x7F) * 100 : 0;
        }
        if (i2c_read8(I2C_DEV_CHARGER, REG12, &v) == ESP_OK) {
            st->charge_ma = (v & 0x7F) * 50;
        }
        if (i2c_read8(I2C_DEV_CHARGER, REG13, &v) == ESP_OK) {
            st->input_limited = (v & 0xC0) != 0;
            st->input_limit_ma = 100 + (v & 0x3F) * 50;
        }
    }
    return ESP_OK;
}

/* Quick check without the battery monitor (for the USB state at startup and in the interrupt path) */
bool charger_usb_present()
{
    uint8_t b = 0;
    return s_present && i2c_read8(I2C_DEV_CHARGER, REG0B, &b) == ESP_OK && (b & 0x04);
}

esp_err_t charger_init()
{
    uint8_t id = 0;
    s_present = i2c_read8(I2C_DEV_CHARGER, REG14, &id) == ESP_OK;
    if (!s_present) {
        ESP_LOGE(TAG, "BQ25895 does not answer");
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "BQ25895 part 0x%x rev %u", (id >> 3) & 0x07, id & 0x03);
    return charger_apply(CONFIG_LK_INPUT_LIMIT_DEFAULT_MA);
}
