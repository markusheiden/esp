/*
 * USB-C configuration channel without a detector chip: the board has the sink's pull-downs Rd (5.1 k) on CC1
 * and CC2 and the ADC reads both lines behind 47 k / 10 nF. The source's pull-up tells how much current it
 * offers; across Rd that gives (USB Type-C, voltage on the sink's CC pin; bands from a secondary source and
 * the thresholds of TI's detector chips, not read in the specification itself):
 *   0.25 .. 0.61 V  default USB (LK_INPUT_LIMIT_DEFAULT_MA)
 *   0.70 .. 1.16 V  1.5 A
 *   1.31 .. 2.04 V  3 A
 * Only the line of the plug's orientation carries the pull-up: the higher of the two counts.
 * A Power Delivery source sends messages on that line for a while after plugging in (pulses between 0 and
 * 1.1 V, a few ms long, at most every 100 ms or so). Nothing answers them here, so the source stays at 5 V
 * with the current its pull-up tells. For the measurement they are disturbances: each line is sampled several
 * times 15 ms apart and the median counts; a higher current is only reported after two readings in a row.
 */
#include <algorithm>

#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <app_priv.h>

static const char *TAG = "usbc";

static constexpr int k_attached_mv = 200; /* below: nothing attached (sink side: vRa max.) */
static constexpr int k_1500_mv = 655;     /* middle of the gap 0.61 .. 0.70 V */
static constexpr int k_3000_mv = 1235;    /* middle of the gap 1.16 .. 1.31 V */
static constexpr int k_samples = 5;
static constexpr int k_sample_gap_ms = 15;

static adc_oneshot_unit_handle_t s_adc = nullptr;
static adc_channel_t s_ch[2];
static adc_cali_handle_t s_cali[2] = {};
static uint32_t s_last_ma = 0, s_reported_ma = 0;

static int line_mv(int i)
{
    return light_driver_adc_mv(s_ch[i], s_cali[i]);
}

/* Higher of the two CC lines in mV, median of several samples each */
static int cc_mv()
{
    int v[2][k_samples];
    for (int n = 0; n < k_samples; n++) {
        if (n) {
            vTaskDelay(pdMS_TO_TICKS(k_sample_gap_ms));
        }
        v[0][n] = line_mv(0);
        v[1][n] = line_mv(1);
    }
    for (auto &line : v) {
        std::sort(line, line + k_samples);
    }
    return std::max(v[0][k_samples / 2], v[1][k_samples / 2]);
}

/* Offered current in mA; 0 = nothing attached or not yet confirmed. Blocks for 60 ms. */
uint32_t usbc_source_ma()
{
    if (!s_adc) {
        return 0;
    }
    const int mv = cc_mv();
    const uint32_t ma = mv < k_attached_mv ? 0
                        : mv < k_1500_mv   ? (uint32_t)CONFIG_LK_INPUT_LIMIT_DEFAULT_MA
                        : mv < k_3000_mv   ? 1500
                                           : 3000;
    /* Less current is taken at once, more only when two readings in a row agree */
    if (ma <= s_reported_ma || ma == s_last_ma) {
        if (ma != s_reported_ma) {
            ESP_LOGI(TAG, "CC %d mV: source offers %u mA", mv, (unsigned)ma);
        }
        s_reported_ma = ma;
    }
    s_last_ma = ma;
    return s_reported_ma;
}

void usbc_init()
{
    adc_oneshot_unit_handle_t adc = light_driver_adc();
    const int gpio[2] = {CONFIG_LK_GPIO_CC1, CONFIG_LK_GPIO_CC2};
    adc_oneshot_chan_cfg_t cfg = {};
    cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
    cfg.atten = ADC_ATTEN_DB_12; /* up to 2.04 V, 5 V behind 47 k with a faulty cable */
    for (int i = 0; i < 2; i++) {
        adc_unit_t unit;
        if (!adc || adc_oneshot_io_to_channel(gpio[i], &unit, &s_ch[i]) != ESP_OK || unit != ADC_UNIT_1 ||
            adc_oneshot_config_channel(adc, s_ch[i], &cfg) != ESP_OK) {
            ESP_LOGE(TAG, "CC%d on GPIO%d: no ADC channel, the input limit stays at the default", i + 1, gpio[i]);
            return;
        }
        s_cali[i] = light_driver_adc_cali(s_ch[i], ADC_ATTEN_DB_12);
    }
    s_adc = adc;
}
