/*
 * Fuel gauge ADI MAX17260 (ModelGauge m5 EZ), 10 mOhm sense resistor on the high side.
 * Register formats per datasheet: capacity 0.5 mAh, current 156.25 uA, voltage 78.125 uV,
 * percentage 1/256 %, temperature 1/256 degC, time 5.625 s, cycles 1 %.
 * After a power-on reset (cell inserted) the gauge needs the cell data once (EZ configuration);
 * afterwards it keeps learning on its own as long as the cell stays in.
 * The temperature comes from TH2 at the cell. TGain and TOff keep their reset values, which are the ones for a
 * 10k NTC with B 3435 (user guide 6597, table 6; TH2: B25/85 3434).
 * Without a cell the gauge does not answer, or reads the charger's output: gauge_read() then
 * reports valid = false.
 */
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <app_priv.h>

static const char *TAG = "gauge";

enum : uint8_t {
    R_STATUS = 0x00, R_ATRATE = 0x04, R_REPCAP = 0x05, R_REPSOC = 0x06, R_TEMP = 0x08, R_VCELL = 0x09,
    R_CURRENT = 0x0A, R_AVGCURRENT = 0x0B, R_FULLCAPREP = 0x10, R_TTE = 0x11, R_CYCLES = 0x17,
    R_DESIGNCAP = 0x18, R_CONFIG = 0x1D, R_ICHGTERM = 0x1E, R_TTF = 0x20, R_VEMPTY = 0x3A, R_FSTAT = 0x3D,
    R_SOFTWAKEUP = 0x60, R_HIBCFG = 0xBA, R_CONFIG2 = 0xBB, R_MODELCFG = 0xDB, R_ATTTE = 0xDD,
};

static constexpr uint16_t k_config_th = 0x8210;   /* Config: TSel (thermistor instead of the chip's own
                                                   * temperature), Ten and ETHRM (measure at TH) */
static constexpr uint16_t k_model_refresh = 0x8000; /* ModelCfg: Refresh; ModelID 0, charge voltage <= 4.25 V, 10k NTC */
static constexpr uint16_t k_model_csel = 0x0004;  /* ModelCfg: CSEL, shunt on the high or low side; found by the gauge
                                                   * itself at power-up. The datasheet says to keep it, the user
                                                   * guide calls the bit read-only: written back as read. */

static bool s_ok = false;

static bool rd(uint8_t reg, uint16_t *v)
{
    return i2c_read16(I2C_DEV_GAUGE, reg, v) == ESP_OK;
}

static bool wr(uint8_t reg, uint16_t v)
{
    return i2c_write16(I2C_DEV_GAUGE, reg, v) == ESP_OK;
}

/* EZ configuration after a power-on reset (ADI user guide 6597, "initialize registers to recommended configuration") */
static bool configure()
{
    uint16_t v = 0, hib = 0, model = 0, config = 0;
    for (int i = 0; i < 100; i++) { /* FStat.DNR: data not ready */
        if (!rd(R_FSTAT, &v)) {
            return false;
        }
        if (!(v & 0x0001)) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (!rd(R_HIBCFG, &hib) || !rd(R_MODELCFG, &model) || !rd(R_CONFIG, &config)) {
        return false; /* nothing changed yet, POR still set: the next reading tries again */
    }
    wr(R_SOFTWAKEUP, 0x0090); /* leave hibernate */
    wr(R_HIBCFG, 0x0000);
    wr(R_SOFTWAKEUP, 0x0000);
    wr(R_DESIGNCAP, (uint16_t)(CONFIG_LK_BATTERY_CAPACITY_MAH * 2));              /* 0.5 mAh */
    /* The charger ends 10 to 20 mA above its setting (BQ25628E datasheet): the gauge expects the middle of that */
    wr(R_ICHGTERM, (uint16_t)((CONFIG_LK_CHARGE_TERM_MA + 15) * 1000 * 100 / 15625)); /* 156.25 uA */
    /* VEmpty: empty at the firmware cut-off (10 mV steps, bits 15..7), recovery 3.88 V (40 mV steps) */
    wr(R_VEMPTY, (uint16_t)(((CONFIG_LK_VBAT_CUTOFF_MV / 10) << 7) | (3880 / 40)));
    wr(R_CONFIG, (uint16_t)(config | k_config_th));
    wr(R_MODELCFG, (uint16_t)(k_model_refresh | (model & k_model_csel)));
    for (int i = 0; i < 100; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (rd(R_MODELCFG, &v) && !(v & 0x8000)) {
            break;
        }
    }
    wr(R_HIBCFG, hib);
    if (rd(R_STATUS, &v)) {
        wr(R_STATUS, (uint16_t)(v & ~0x0002)); /* clear POR */
    }
    rd(R_MODELCFG, &model);
    rd(R_CONFIG, &config);
    ESP_LOGI(TAG, "Configured for %d mAh (ModelCfg 0x%04x, Config 0x%04x)", CONFIG_LK_BATTERY_CAPACITY_MAH, model, config);
    if ((config & k_config_th) != k_config_th) {
        ESP_LOGW(TAG, "Thermistor not selected: the temperature is the gauge's own, not the cell's");
    }
    return true;
}

bool gauge_init()
{
    uint16_t st = 0;
    s_ok = rd(R_STATUS, &st);
    if (!s_ok) {
        ESP_LOGW(TAG, "MAX17260 does not answer (no cell?)");
        return false;
    }
    if (st & 0x0002) { /* POR: cell was inserted or the gauge lost power */
        s_ok = configure();
    }
    return s_ok;
}

bool gauge_read(gauge_data_t *d)
{
    *d = {};
    uint16_t st = 0, v = 0;
    if (!rd(R_STATUS, &st)) {
        s_ok = false;
        return false;
    }
    if (!s_ok || (st & 0x0002)) {
        s_ok = configure(); /* cell inserted while running */
        if (!s_ok) {
            return false;
        }
    }
    bool ok = true;
    ok &= rd(R_VCELL, &v);
    d->mv = (int)((uint32_t)v * 78125u / 1000000u);
    ok &= rd(R_CURRENT, &v);
    d->ma = (int)((int16_t)v) * 15625 / 100000; /* positive = charging */
    ok &= rd(R_AVGCURRENT, &v);
    d->avg_ma = (int)((int16_t)v) * 15625 / 100000;
    ok &= rd(R_REPSOC, &v);
    d->soc_x10 = (int)((uint32_t)v * 10u / 256u);
    ok &= rd(R_REPCAP, &v);
    d->remaining_mah = v / 2;
    ok &= rd(R_FULLCAPREP, &v);
    d->full_mah = v / 2;
    ok &= rd(R_TEMP, &v);
    d->temp_c = (int)((int16_t)v) / 256;
    ok &= rd(R_CYCLES, &v);
    d->cycles_x100 = v;
    ok &= rd(R_TTE, &v);
    d->tte_s = v == 0xFFFF ? 0 : (uint32_t)v * 5625u / 1000u;
    ok &= rd(R_TTF, &v);
    d->ttf_s = v == 0xFFFF ? 0 : (uint32_t)v * 5625u / 1000u;
    /* a cell voltage outside the plausible range means no cell (gauge fed from the charger output) */
    d->valid = ok && d->mv > 2000 && d->mv < 4500;
    return d->valid;
}

/* Time to empty at a given discharge current (AtRate function), 0 = unknown */
uint32_t gauge_time_at_rate_s(uint32_t discharge_ma)
{
    uint16_t v = 0;
    if (!s_ok || discharge_ma == 0) {
        return 0;
    }
    int16_t rate = (int16_t)(-(int32_t)(discharge_ma * 100000u / 15625u));
    if (!wr(R_ATRATE, (uint16_t)rate)) {
        return 0;
    }
    vTaskDelay(pdMS_TO_TICKS(400)); /* results follow with the next gauge update (351 ms active) */
    if (!rd(R_ATTTE, &v) || v == 0xFFFF) {
        return 0;
    }
    return (uint32_t)v * 5625u / 1000u;
}
