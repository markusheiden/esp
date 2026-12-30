/*
 * I2C bus (GPIO22 SDA, GPIO23 SCL, 400 kHz, charger 100 kHz, pull-ups on the board) with the four devices:
 * BQ25628E charger 0x6A, MAX17260 fuel gauge 0x36, MCP4725A1 DAC 0x62,
 * NT3H2111 NFC tag 0x55 (only powered while nfc.cpp uses it).
 * A recursive lock serialises transfers, so the Matter thread and the strip task may both use the bus;
 * i2c_bus_lock() keeps the others off it for longer (the NFC tag disturbs the lines while it starts).
 * A device that does not answer (no cell: gauge unpowered) returns an
 * error; callers must cope with that.
 */
#include <driver/i2c_master.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <app_priv.h>

static const char *TAG = "i2c";
static i2c_master_bus_handle_t s_bus = nullptr;
static i2c_master_dev_handle_t s_dev[I2C_DEV_COUNT] = {};
static const uint8_t k_addr[I2C_DEV_COUNT] = {0x6A, 0x36, 0x62, 0x55};
static constexpr int k_timeout_ms = 20;
static SemaphoreHandle_t s_lock = nullptr;

void i2c_bus_lock()
{
    if (s_lock) {
        xSemaphoreTakeRecursive(s_lock, portMAX_DELAY);
    }
}

void i2c_bus_unlock()
{
    if (s_lock) {
        xSemaphoreGiveRecursive(s_lock);
    }
}

namespace {
struct BusLock {
    BusLock() { i2c_bus_lock(); }
    ~BusLock() { i2c_bus_unlock(); }
};
} // namespace

esp_err_t i2c_bus_init()
{
    if (s_bus) {
        return ESP_OK;
    }
    if (!s_lock) {
        s_lock = xSemaphoreCreateRecursiveMutex();
        if (!s_lock) {
            return ESP_ERR_NO_MEM;
        }
    }
    i2c_master_bus_config_t cfg = {};
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = (gpio_num_t)CONFIG_LK_GPIO_I2C_SDA;
    cfg.scl_io_num = (gpio_num_t)CONFIG_LK_GPIO_I2C_SCL;
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = false; /* 4k7 on the board */
#if CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP
    cfg.flags.allow_pd = true; /* keep the configuration across light sleep */
#endif
    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bus: %s", esp_err_to_name(err));
        return err;
    }
    for (int i = 0; i < I2C_DEV_COUNT; i++) {
        i2c_device_config_t d = {};
        d.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        d.device_address = k_addr[i];
        /* at 400 kHz the charger needs 90 us between two transfers (datasheet), at 100 kHz none */
        d.scl_speed_hz = i == I2C_DEV_CHARGER ? 100000 : 400000;
        err = i2c_master_bus_add_device(s_bus, &d, &s_dev[i]);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

bool i2c_probe(i2c_dev_t dev)
{
    BusLock lock;
    return s_bus && i2c_master_probe(s_bus, k_addr[dev], k_timeout_ms) == ESP_OK;
}

esp_err_t i2c_write(i2c_dev_t dev, const uint8_t *data, size_t len)
{
    BusLock lock;
    return s_dev[dev] ? i2c_master_transmit(s_dev[dev], data, len, k_timeout_ms) : ESP_ERR_INVALID_STATE;
}

esp_err_t i2c_read_reg(i2c_dev_t dev, uint8_t reg, uint8_t *data, size_t len)
{
    BusLock lock;
    return s_dev[dev] ? i2c_master_transmit_receive(s_dev[dev], &reg, 1, data, len, k_timeout_ms)
                      : ESP_ERR_INVALID_STATE;
}

esp_err_t i2c_read_raw(i2c_dev_t dev, uint8_t *data, size_t len)
{
    BusLock lock;
    return s_dev[dev] ? i2c_master_receive(s_dev[dev], data, len, k_timeout_ms) : ESP_ERR_INVALID_STATE;
}

esp_err_t i2c_write8(i2c_dev_t dev, uint8_t reg, uint8_t val)
{
    const uint8_t b[2] = {reg, val};
    return i2c_write(dev, b, sizeof(b));
}

esp_err_t i2c_read8(i2c_dev_t dev, uint8_t reg, uint8_t *val)
{
    return i2c_read_reg(dev, reg, val, 1);
}

esp_err_t i2c_update8(i2c_dev_t dev, uint8_t reg, uint8_t mask, uint8_t val)
{
    BusLock lock; /* read and write back as one step */
    uint8_t v = 0;
    esp_err_t err = i2c_read8(dev, reg, &v);
    if (err != ESP_OK) {
        return err;
    }
    uint8_t n = (uint8_t)((v & ~mask) | (val & mask));
    return n == v ? ESP_OK : i2c_write8(dev, reg, n);
}

/* 16-bit registers, low byte first (MAX17260, BQ25628E) */
esp_err_t i2c_write16(i2c_dev_t dev, uint8_t reg, uint16_t val)
{
    const uint8_t b[3] = {reg, (uint8_t)(val & 0xFF), (uint8_t)(val >> 8)};
    return i2c_write(dev, b, sizeof(b));
}

esp_err_t i2c_read16(i2c_dev_t dev, uint8_t reg, uint16_t *val)
{
    uint8_t b[2] = {};
    esp_err_t err = i2c_read_reg(dev, reg, b, 2);
    if (err == ESP_OK) {
        *val = (uint16_t)(b[0] | (b[1] << 8));
    }
    return err;
}

esp_err_t i2c_update16(i2c_dev_t dev, uint8_t reg, uint16_t mask, uint16_t val)
{
    BusLock lock; /* read and write back as one step */
    uint16_t v = 0;
    esp_err_t err = i2c_read16(dev, reg, &v);
    if (err != ESP_OK) {
        return err;
    }
    uint16_t n = (uint16_t)((v & ~mask) | (val & mask));
    return n == v ? ESP_OK : i2c_write16(dev, reg, n);
}
