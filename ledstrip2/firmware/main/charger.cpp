/*
 * Charger with power path TI BQ25628E (register map: datasheet SLUSFA4C, section 8.6).
 *
 * Cell limits must hold without the ESP. After power-on the chip runs on its defaults (320 mA, 4.2 V), which are
 * safe; an expired watchdog would reset part of the settings. charger_apply() writes the limits and then disables
 * the watchdog, so the values survive an ESP hang and light sleep. It is called at every start, at every
 * interrupt and at every battery measurement.
 *
 * Input current: the limit comes from the CC lines (usbc.cpp), the ILIM resistor caps it at 2.69 A in hardware.
 * The chip sets its limit register back to 3.2 A whenever the adapter is removed. Therefore the board waits for
 * the next adapter with the default limit and a small charge current; the full current follows once the source
 * is known.
 *
 * The chip does not tell "charging finished" from "not charging": both read as CHG_STAT 0. Finished is therefore
 * confirmed with the cell voltage. Its ADC is only switched on for a single conversion; the thermistor channel
 * stays off, because on battery it would switch on the 5 V regulator.
 */
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <app_priv.h>

static const char *TAG = "charger";
static bool s_present = false;
static bool s_full_charge = false; /* charge to LK_CHARGE_FULL_MV instead of LK_CHARGE_MV */

enum : uint8_t {
    /* 16 bit, low byte first */
    REG_ICHG = 0x02,     /* [10:5] 40 mA */
    REG_VREG = 0x04,     /* [11:3] 10 mV */
    REG_IINDPM = 0x06,   /* [11:4] 20 mA; 3.2 A after every adapter removal */
    REG_ITERM = 0x12,    /* [7:2] 5 mA */
    REG_VBUS_ADC = 0x2C, /* [14:2] 3.97 mV */
    REG_IBAT_ADC = 0x2A, /* [15:2] 4 mA, signed, positive = charging */
    REG_VBAT_ADC = 0x30, /* [12:1] 1.99 mV */
    REG_VSYS_ADC = 0x32, /* [12:1] 1.99 mV */
    /* 8 bit */
    REG_CTRL1 = 0x16,    /* EN_CHG 5, EN_HIZ 4, WATCHDOG[1:0] (0 = off) */
    REG_NTC0 = 0x1A,     /* TS_IGNORE 7, TS_ISET_WARM[3:2], TS_ISET_COOL[1:0] */
    REG_STATUS0 = 0x1D,  /* TREG 5, IINDPM 3, VINDPM 2, SAFETY_TMR 1 */
    REG_STATUS1 = 0x1E,  /* CHG_STAT[4:3], VBUS_STAT[2:0] */
    REG_FAULT = 0x1F,    /* VBUS 7, BAT 6, SYS 5, TSHUT 3, TS_STAT[2:0] */
    REG_FAULT_FLAG = 0x22, /* same bits latched, cleared by reading */
    REG_MASK0 = 0x23,    /* ADC_DONE 6, TREG 5, VSYS 4, IINDPM 3, VINDPM 2 */
    REG_ADC_CTRL = 0x26, /* ADC_EN 7, one-shot 6, sample speed[5:4] (0 = 12 bit) */
    REG_ADC_OFF = 0x27,  /* channels off: IBUS 7, IBAT 6, VBUS 5, VBAT 4, VSYS 3, TS 2, TDIE 1, PMID 0 */
    REG_PART = 0x38,     /* PN[5:3] = 4, rev[2:0] */
};

static constexpr int k_ichg_wait_ma = 320;    /* charge current while no adapter is present (chip default) */
static constexpr int k_ichg_max_ma = 2000;
static constexpr int k_vreg_max_mv = 4200;    /* never above, whatever the configuration says */
static constexpr int k_full_margin_mv = 150;  /* the chip charges again 100 mV below the charge voltage */
static constexpr uint8_t k_fault_bits = 0xE8;

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int target_mv()
{
    return clamp(s_full_charge ? CONFIG_LK_CHARGE_FULL_MV : CONFIG_LK_CHARGE_MV, 3500, k_vreg_max_mv);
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

/* Quick check without the battery monitor (for the USB state at startup and in the interrupt path) */
bool charger_usb_present()
{
    uint8_t b = 0;
    return s_present && i2c_read8(I2C_DEV_CHARGER, REG_STATUS1, &b) == ESP_OK && (b & 0x07);
}

esp_err_t charger_apply(uint32_t input_limit_ma)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    const int ichg_ma = charger_usb_present() ? clamp(CONFIG_LK_CHARGE_MA, 40, k_ichg_max_ma) : k_ichg_wait_ma;
    const uint16_t iin = (uint16_t)(clamp((int)input_limit_ma, 100, 3200) / 20);
    esp_err_t err = ESP_OK;
    /* input limit first, watchdog last; all steps round down */
    err |= i2c_update16(I2C_DEV_CHARGER, REG_IINDPM, 0x0FF0, (uint16_t)(iin << 4));
    err |= i2c_update16(I2C_DEV_CHARGER, REG_ICHG, 0x07E0, (uint16_t)((ichg_ma / 40) << 5));
    err |= i2c_update16(I2C_DEV_CHARGER, REG_VREG, 0x0FF8, (uint16_t)((target_mv() / 10) << 3));
    err |= i2c_update16(I2C_DEV_CHARGER, REG_ITERM, 0x00FC, (uint16_t)((clamp(CONFIG_LK_CHARGE_TERM_MA, 5, 310) / 5) << 2));
    err |= i2c_update8(I2C_DEV_CHARGER, REG_NTC0, 0x8C, 0x00);  /* thermistor counts, no charging above 45 degC */
    err |= i2c_update8(I2C_DEV_CHARGER, REG_MASK0, 0x7C, 0x7C); /* interrupts only for plug, phase and faults */
    err |= i2c_update8(I2C_DEV_CHARGER, REG_CTRL1, 0x33, 0x20); /* charging on, no HIZ, watchdog off */
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "apply failed");
        return ESP_FAIL;
    }
    return ESP_OK;
}

/* One conversion of the channels not in off_mask; 12 bit take about 25 ms per channel */
static bool convert_once(uint8_t off_mask)
{
    if (i2c_write8(I2C_DEV_CHARGER, REG_ADC_OFF, off_mask) != ESP_OK ||
        i2c_write8(I2C_DEV_CHARGER, REG_ADC_CTRL, 0xC0) != ESP_OK) {
        return false;
    }
    for (int i = 0; i < 40; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        uint8_t c = 0;
        if (i2c_read8(I2C_DEV_CHARGER, REG_ADC_CTRL, &c) == ESP_OK && !(c & 0x80)) {
            return true;
        }
    }
    i2c_write8(I2C_DEV_CHARGER, REG_ADC_CTRL, 0x40); /* off: it must not keep running on the cell */
    return false;
}

static int read_scaled(uint8_t reg, int shift, uint16_t mask, int uv_per_bit)
{
    uint16_t v = 0;
    return i2c_read16(I2C_DEV_CHARGER, reg, &v) == ESP_OK ? ((v >> shift) & mask) * uv_per_bit / 1000 : 0;
}

esp_err_t charger_read(charger_status_t *st, bool convert)
{
    *st = {};
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t s0 = 0, s1 = 0, f = 0, latched = 0;
    if (i2c_read8(I2C_DEV_CHARGER, REG_STATUS0, &s0) != ESP_OK ||
        i2c_read8(I2C_DEV_CHARGER, REG_STATUS1, &s1) != ESP_OK || i2c_read8(I2C_DEV_CHARGER, REG_FAULT, &f) != ESP_OK) {
        return ESP_FAIL;
    }
    i2c_read8(I2C_DEV_CHARGER, REG_FAULT_FLAG, &latched);
    st->usb = (s1 & 0x07) != 0;
    st->fault = f & k_fault_bits;
    st->thermal_regulation = (s0 & 0x20) != 0;
    st->input_limited = (s0 & 0x0C) != 0;
    const bool timer = (s0 & 0x02) != 0;
    if (st->usb) {
        /* zones in which it does not charge: 1 cold, 2 hot, 4 warm (45..60 degC), 7 no bias voltage.
         * On battery the thermistor has no supply and always reads as cold. */
        const uint8_t ts = f & 0x07;
        st->ntc_fault = (ts == 1 || ts == 2 || ts == 4 || ts == 7) ? ts : 0;
    }
    if ((latched & k_fault_bits) && (latched & k_fault_bits) != st->fault) {
        ESP_LOGW(TAG, "Fault (latched) 0x%02x", latched);
    }
    if (timer) {
        ESP_LOGW(TAG, "Charge timer expired");
    }

    const bool charging = ((s1 >> 3) & 0x03) != 0;
    const bool maybe_done = st->usb && !charging && !st->fault && !st->ntc_fault && !timer;
    if ((convert || maybe_done) && convert_once(convert ? 0x87 : 0xEF)) {
        st->vbat_mv = read_scaled(REG_VBAT_ADC, 1, 0x0FFF, 1990);
        if (convert) {
            uint16_t v = 0;
            st->vsys_mv = read_scaled(REG_VSYS_ADC, 1, 0x0FFF, 1990);
            st->vbus_mv = read_scaled(REG_VBUS_ADC, 2, 0x1FFF, 3970);
            if (i2c_read16(I2C_DEV_CHARGER, REG_IBAT_ADC, &v) == ESP_OK) {
                st->charge_ma = ((int16_t)v >> 2) * 4;
            }
            if (i2c_read16(I2C_DEV_CHARGER, REG_IINDPM, &v) == ESP_OK) {
                st->input_limit_ma = ((v >> 4) & 0xFF) * 20;
            }
        }
    }
    st->charge = !st->usb ? CHARGE_OFF
               : charging ? CHARGE_FAST
               : maybe_done && st->vbat_mv >= target_mv() - k_full_margin_mv ? CHARGE_DONE
                                                                             : CHARGE_OFF;
    return ESP_OK;
}

esp_err_t charger_init()
{
    uint8_t id = 0;
    s_present = i2c_read8(I2C_DEV_CHARGER, REG_PART, &id) == ESP_OK;
    if (!s_present) {
        ESP_LOGE(TAG, "BQ25628E does not answer");
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "BQ25628E part 0x%x rev %u", (id >> 3) & 0x07, id & 0x07);
    return charger_apply(CONFIG_LK_INPUT_LIMIT_DEFAULT_MA);
}
