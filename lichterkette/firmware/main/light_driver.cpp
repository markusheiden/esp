/*
 * Lichterkette: TPS61023-Boost (BOOST_EN) + AO3400 Low-Side-Schalter (LED_PWM).
 *
 * Reihenfolge Einschalten: BOOST_EN=1 -> kurz warten -> PWM-Duty setzen.
 * Reihenfolge Ausschalten: Duty=0 -> BOOST_EN=0.
 * Solange die Kette leuchtet, wird Light Sleep per PM-Lock verhindert (LEDC laeuft
 * im Light Sleep nicht zuverlaessig weiter; die LEDs ziehen ohnehin ein Vielfaches
 * des MCU-Stroms). Im Aus-Zustand halten R10/R19 (Pull-down) beide Pins sicher low.
 */
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>

#include <esp_matter.h>
#include <app_priv.h>

using namespace esp_matter;
using namespace chip::app::Clusters;

static const char *TAG = "light";

static constexpr ledc_mode_t k_mode = LEDC_LOW_SPEED_MODE;
static constexpr ledc_channel_t k_channel = LEDC_CHANNEL_0;
static constexpr ledc_timer_t k_timer = LEDC_TIMER_0;
static constexpr ledc_timer_bit_t k_res = LEDC_TIMER_12_BIT;
static constexpr uint32_t k_duty_max = (1u << 12) - 1;

static bool s_want_on = false;      /* Sollzustand aus Matter */
static uint8_t s_level = 254;       /* Matter-Level 1..254 */
static std::atomic<bool> s_inhibit{false};
static bool s_hw_on = false;        /* tatsaechlicher Zustand */

#if CONFIG_PM_ENABLE
static esp_pm_lock_handle_t s_pm_lock = nullptr;
#endif

/* Wahrnehmungsgerechte Kurve: Duty ~ Level^2 */
static uint32_t level_to_duty(uint8_t level)
{
    if (level == 0) {
        return 0;
    }
    uint32_t l = level;
    uint32_t duty = (l * l * k_duty_max) / (254u * 254u);
    return duty ? duty : 1;
}

static void apply()
{
    bool on = s_want_on && !s_inhibit.load();
    if (on) {
        if (!s_hw_on) {
#if CONFIG_PM_ENABLE
            esp_pm_lock_acquire(s_pm_lock);
#endif
            gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_BOOST_EN, 1);
            vTaskDelay(pdMS_TO_TICKS(CONFIG_LK_BOOST_SETTLE_MS));
            s_hw_on = true;
        }
        ledc_set_duty(k_mode, k_channel, level_to_duty(s_level));
        ledc_update_duty(k_mode, k_channel);
    } else if (s_hw_on) {
        ledc_set_duty(k_mode, k_channel, 0);
        ledc_update_duty(k_mode, k_channel);
        gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_BOOST_EN, 0);
        s_hw_on = false;
#if CONFIG_PM_ENABLE
        esp_pm_lock_release(s_pm_lock);
#endif
    }
    ESP_LOGI(TAG, "want=%d level=%u inhibit=%d -> hw=%d", s_want_on, s_level, s_inhibit.load(), s_hw_on);
}

esp_err_t light_driver_init()
{
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << CONFIG_LK_GPIO_BOOST_EN;
    io.mode = GPIO_MODE_OUTPUT;
    io.pull_down_en = GPIO_PULLDOWN_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level((gpio_num_t)CONFIG_LK_GPIO_BOOST_EN, 0);

    ledc_timer_config_t t = {};
    t.speed_mode = k_mode;
    t.duty_resolution = k_res;
    t.timer_num = k_timer;
    t.freq_hz = CONFIG_LK_PWM_FREQ_HZ;
    t.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&t));

    ledc_channel_config_t c = {};
    c.gpio_num = CONFIG_LK_GPIO_LED_PWM;
    c.speed_mode = k_mode;
    c.channel = k_channel;
    c.timer_sel = k_timer;
    c.duty = 0;
    c.hpoint = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&c));

#if CONFIG_PM_ENABLE
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "lichterkette", &s_pm_lock));
#endif
    return ESP_OK;
}

esp_err_t light_driver_set_power(bool on)
{
    s_want_on = on;
    apply();
    return ESP_OK;
}

esp_err_t light_driver_set_level(uint8_t matter_level)
{
    if (matter_level == 0xFF) { /* null */
        return ESP_OK;
    }
    s_level = matter_level ? matter_level : 1;
    if (s_hw_on) {
        apply();
    }
    return ESP_OK;
}

esp_err_t light_driver_apply_from_matter(uint16_t endpoint_id)
{
    esp_matter_attr_val_t val = {};
    if (attribute::get_val(endpoint_id, LevelControl::Id, LevelControl::Attributes::CurrentLevel::Id, &val) == ESP_OK &&
        val.type != ESP_MATTER_VAL_TYPE_INVALID) {
        uint8_t l = val.val.u8; /* nullable: 0xFF = null */
        s_level = (l == 0 || l == 0xFF) ? 254 : l;
    }
    if (attribute::get_val(endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id, &val) == ESP_OK) {
        s_want_on = val.val.b;
    }
    apply();
    return ESP_OK;
}

void light_driver_set_inhibit(bool inhibit)
{
    if (s_inhibit.exchange(inhibit) != inhibit) {
        ESP_LOGW(TAG, "Akku-Sperre %s", inhibit ? "AKTIV" : "aufgehoben");
        apply();
    }
}

bool light_driver_is_inhibited()
{
    return s_inhibit.load();
}
