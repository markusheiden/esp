#pragma once
/* The parts of ESP-IDF, esp-matter and the Matter SDK that battery.cpp and light_driver.cpp use. Functions without a
 * body are implemented by the simulated board (board_sim.cpp), the others do nothing. */
#include "sdkconfig.h"
#include <cinttypes>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CONFIG_PM_ENABLE 1
#define CHIP_DEVICE_CONFIG_ENABLE_THREAD 0
#define IRAM_ATTR
typedef int esp_err_t;
enum { ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_INVALID_ARG = 0x102, ESP_ERR_INVALID_STATE = 0x103, ESP_ERR_NOT_FINISHED = 0x10c };
#define ESP_ERROR_CHECK(x) do { if ((x) != ESP_OK) { puts("ESP_ERROR_CHECK failed: " #x); abort(); } } while (0)

/* Log */
void sim_log(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#define ESP_LOGE(tag, ...) sim_log('E', tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) sim_log('W', tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) sim_log('I', tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) do {} while (0)

/* ADC: the raw value already is the voltage at the pin in mV, the channel is the GPIO number */
typedef void *adc_oneshot_unit_handle_t, *adc_cali_handle_t;
typedef int adc_channel_t, adc_unit_t;
#define ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED 1
enum { ADC_UNIT_1 = 0, ADC_ATTEN_DB_12 = 3, ADC_BITWIDTH_DEFAULT = 0 };
struct adc_cali_curve_fitting_config_t { int unit_id, chan, atten, bitwidth; };
struct adc_oneshot_unit_init_cfg_t { int unit_id; };
struct adc_oneshot_chan_cfg_t { int atten, bitwidth; };
inline bool sim_adc_open = false; /* must only exist during a measurement (standby current) */
esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t, int channel, int *raw);
inline esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *, adc_cali_handle_t *h) { *h = (void *)1; return ESP_OK; }
inline esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t, int raw, int *mv) { *mv = raw; return ESP_OK; }
inline esp_err_t adc_oneshot_io_to_channel(int io, int *unit, int *channel) { *unit = ADC_UNIT_1; *channel = io; return ESP_OK; }
inline esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t *, adc_oneshot_unit_handle_t *h) { *h = (void *)1; bool e = sim_adc_open; sim_adc_open = true; return e ? ESP_FAIL : ESP_OK; }
inline esp_err_t adc_oneshot_del_unit(adc_oneshot_unit_handle_t) { sim_adc_open = false; return ESP_OK; }
inline esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t, int, const adc_oneshot_chan_cfg_t *) { return ESP_OK; }

/* GPIO */
typedef int gpio_num_t;
enum { GPIO_NUM_NC = -1 };
enum { GPIO_MODE_INPUT, GPIO_MODE_OUTPUT, GPIO_MODE_OUTPUT_OD };
enum { GPIO_PULLUP_DISABLE = 0, GPIO_PULLDOWN_DISABLE = 0, GPIO_PULLDOWN_ENABLE = 1 };
struct gpio_config_t { uint64_t pin_bit_mask; int mode, pull_up_en, pull_down_en; };
esp_err_t gpio_set_level(int gpio, int level);
int gpio_get_level(int gpio);
inline esp_err_t gpio_config(const gpio_config_t *) { return ESP_OK; }
inline esp_err_t gpio_set_direction(int, int) { return ESP_OK; }
inline esp_err_t gpio_sleep_sel_dis(int) { return ESP_OK; }
inline esp_err_t gpio_pullup_en(int) { return ESP_OK; }
inline esp_err_t gpio_pullup_dis(int) { return ESP_OK; }
inline esp_err_t gpio_pulldown_en(int) { return ESP_OK; }
inline esp_err_t gpio_pulldown_dis(int) { return ESP_OK; }

/* LEDC (PWM) */
typedef int ledc_mode_t, ledc_channel_t, ledc_timer_t, ledc_timer_bit_t;
enum { LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0 = 0, LEDC_TIMER_0 = 0, LEDC_TIMER_10_BIT = 10, LEDC_USE_XTAL_CLK = 1 };
enum { LEDC_SLEEP_MODE_NO_ALIVE_NO_PD, LEDC_SLEEP_MODE_NO_ALIVE_ALLOW_PD };
struct ledc_timer_config_t { int speed_mode, duty_resolution, timer_num, freq_hz, clk_cfg; };
struct ledc_channel_config_t { int gpio_num, speed_mode, channel, timer_sel, duty, hpoint, sleep_mode; };
inline esp_err_t ledc_set_duty(int, int, uint32_t) { return ESP_OK; }
esp_err_t ledc_update_duty(int, int);
struct ledc_dev_stub { struct { struct { struct { uint32_t duty; } duty; } channel[1]; } channel_group[1]; };
inline ledc_dev_stub LEDC; /* duty in 1/16 counts */
inline esp_err_t ledc_timer_config(const ledc_timer_config_t *) { return ESP_OK; }
inline esp_err_t ledc_channel_config(const ledc_channel_config_t *) { return ESP_OK; }

/* USB, power management, ROM, FreeRTOS */
struct usb_serial_jtag_pull_override_vals_t { bool dp_pu, dm_pu, dp_pd, dm_pd; };
inline void usb_serial_jtag_ll_phy_enable_pull_override(const usb_serial_jtag_pull_override_vals_t *) {}
inline void usb_serial_jtag_ll_phy_disable_pull_override() {}
void usb_serial_jtag_ll_phy_enable_pad(bool on);
/* A computer sends USB frames all the time: the number is another one at every look */
struct usb_frame_stub { operator uint32_t() { static uint32_t n = 0; return ++n; } };
inline struct { struct { int pad_pull_override; } conf0; struct { usb_frame_stub sof_frame_index; } fram_num; } USB_SERIAL_JTAG;
enum { SLEEP_EVENT_HW_EXIT_SLEEP };
struct esp_sleep_event_cb_config_t { esp_err_t (*cb)(void *, void *); };
inline esp_err_t esp_sleep_register_event_callback(int, const esp_sleep_event_cb_config_t *) { return ESP_OK; }
inline void pmu_sleep_enable_regdma_backup() {}
typedef void *esp_pm_lock_handle_t;
enum { ESP_PM_NO_LIGHT_SLEEP };
struct esp_pm_sleep_cbs_register_config_t { esp_err_t (*enter_cb)(int64_t, void *); esp_err_t (*exit_cb)(int64_t, void *); };
inline int sim_light_lock = 0, sim_other_lock = 0; /* how often held */
inline esp_err_t esp_pm_lock_create(int, int, const char *name, esp_pm_lock_handle_t *h)
{
    *h = strcmp(name, "fairy_light") ? &sim_other_lock : &sim_light_lock;
    return ESP_OK;
}
inline esp_err_t esp_pm_lock_acquire(esp_pm_lock_handle_t h) { ++*(int *)h; return ESP_OK; }
inline esp_err_t esp_pm_lock_release(esp_pm_lock_handle_t h) { --*(int *)h; return ESP_OK; }
/* What the PWM needs in light sleep: all of it or nothing */
inline int sim_kept[5] = {};
enum { ESP_SLEEP_DIG_USE_XTAL_MODE, ESP_SLEEP_CLOCK_LEDC, ESP_SLEEP_CLOCK_IOMUX, ESP_PD_DOMAIN_MODEM, ESP_PD_DOMAIN_TOP };
enum { ESP_SLEEP_CLOCK_OPTION_GATE, ESP_SLEEP_CLOCK_OPTION_UNGATE, ESP_PD_OPTION_OFF = 0, ESP_PD_OPTION_ON };
inline esp_err_t esp_sleep_sub_mode_config(int mode, bool on) { sim_kept[mode] += on ? 1 : -1; return ESP_OK; }
inline esp_err_t esp_sleep_clock_config(int clock, int on) { return esp_sleep_sub_mode_config(clock, on); }
inline esp_err_t esp_sleep_pd_config(int domain, int on) { return esp_sleep_sub_mode_config(domain, on); }
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
inline esp_err_t esp_pm_light_sleep_register_cbs(const esp_pm_sleep_cbs_register_config_t *) { return ESP_OK; }
inline void esp_rom_delay_us(int) {}
#define pdMS_TO_TICKS(ms) (ms)
void vTaskDelay(int ms);

/* esp_timer */
struct SimTimer;
typedef SimTimer *esp_timer_handle_t;
struct esp_timer_create_args_t { void (*callback)(void *); void *arg; int dispatch_method; const char *name; bool skip_unhandled_events; };
int64_t esp_timer_get_time();
esp_err_t esp_timer_create(const esp_timer_create_args_t *, esp_timer_handle_t *);
esp_err_t esp_timer_start_once(esp_timer_handle_t, uint64_t us);
esp_err_t esp_timer_start_periodic(esp_timer_handle_t, uint64_t us);
esp_err_t esp_timer_stop(esp_timer_handle_t);

/* NVS: one blob is enough here */
typedef int nvs_handle_t;
enum { NVS_READONLY, NVS_READWRITE };
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *data, size_t *len);
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *data, size_t len);
esp_err_t nvs_get_i32(nvs_handle_t, const char *key, int32_t *value);
inline esp_err_t nvs_open(const char *, int, nvs_handle_t *h) { *h = 1; return ESP_OK; }
inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
inline void nvs_close(nvs_handle_t) {}

/* Matter */
#define LogErrorOnFailure(x) (void)(x)
namespace chip {
namespace DeviceLayer {
struct ChipDeviceEvent;
struct PlatformManager { int ScheduleWork(void (*work)(intptr_t), intptr_t arg); };
PlatformManager &PlatformMgr();
} // namespace DeviceLayer
namespace app::Clusters {
namespace OnOff { constexpr uint32_t Id = 0x06; namespace Attributes::OnOff { constexpr uint32_t Id = 0; } }
namespace LevelControl { constexpr uint32_t Id = 0x08; namespace Attributes::CurrentLevel { constexpr uint32_t Id = 0; } }
namespace PowerSource {
constexpr uint32_t Id = 0x2f;
namespace Attributes {
namespace BatVoltage { constexpr uint32_t Id = 0x0b; }
namespace BatPercentRemaining { constexpr uint32_t Id = 0x0c; }
namespace BatTimeRemaining { constexpr uint32_t Id = 0x0d; }
namespace BatChargeLevel { constexpr uint32_t Id = 0x0e; }
namespace BatChargeState { constexpr uint32_t Id = 0x1a; }
} // namespace Attributes
} // namespace PowerSource
namespace Identify {
enum class EffectIdentifierEnum : uint8_t { kBlink = 0, kBreathe = 1, kOkay = 2, kChannelChange = 0x0b, kFinishEffect = 0xfe, kStopEffect = 0xff };
}
} // namespace app::Clusters
} // namespace chip

template <class T> struct nullable {
    bool null;
    T v;
    nullable() : null(true), v() {}
    nullable(T x) : null(false), v(x) {}
    bool is_null() const { return null; }
    T value() const { return v; }
};
enum { ESP_MATTER_VAL_TYPE_INVALID = 0, SIM_VAL_TYPE = 1 };
struct esp_matter_attr_val_t {
    int type;
    union { bool b; uint8_t u8; uint32_t u32; } val;
    bool null;
};
inline esp_matter_attr_val_t esp_matter_bool(bool b) { esp_matter_attr_val_t v = {}; v.type = SIM_VAL_TYPE; v.val.b = b; return v; }
inline esp_matter_attr_val_t esp_matter_enum8(uint8_t x) { esp_matter_attr_val_t v = {}; v.type = SIM_VAL_TYPE; v.val.u8 = x; return v; }
inline esp_matter_attr_val_t esp_matter_nullable_uint8(nullable<uint8_t> x) { esp_matter_attr_val_t v = {}; v.type = SIM_VAL_TYPE; v.val.u8 = x.v; v.null = x.null; return v; }
inline esp_matter_attr_val_t esp_matter_nullable_uint32(nullable<uint32_t> x) { esp_matter_attr_val_t v = {}; v.type = SIM_VAL_TYPE; v.val.u32 = x.v; v.null = x.null; return v; }

extern int sim_stack_locks;
#define portMAX_DELAY 0xffffffffu
namespace esp_matter {
namespace lock {
struct ScopedChipStackLock {
    ScopedChipStackLock(uint32_t) { sim_stack_locks++; }
    ~ScopedChipStackLock() { sim_stack_locks--; }
};
} // namespace lock
struct endpoint_t;
struct cluster_t;
struct attribute_t;
enum { CLUSTER_FLAG_SERVER = 1 };
namespace attribute {
esp_err_t get_val(uint16_t endpoint, uint32_t cluster, uint32_t attribute, esp_matter_attr_val_t *v);
esp_err_t update(uint16_t endpoint, uint32_t cluster, uint32_t attribute, esp_matter_attr_val_t *v);
inline attribute_t *get(uint16_t, uint32_t, uint32_t) { return nullptr; }
inline esp_err_t set_val(attribute_t *, esp_matter_attr_val_t *, bool) { return ESP_OK; }
} // namespace attribute
namespace cluster::power_source {
struct config_t {
    int status, order;
    char description[60];
    uint32_t feature_flags;
    struct {
        struct { int bat_charge_level; bool bat_replacement_needed; int bat_replaceability; } battery;
        struct { int bat_charge_state; bool bat_functional_while_charging; } rechargeable;
    } features;
};
namespace feature::battery { inline uint32_t get_id() { return 2; } }
namespace feature::rechargeable { inline uint32_t get_id() { return 4; } }
inline cluster_t *create(endpoint_t *, config_t *, int) { return (cluster_t *)1; }
namespace attribute {
template <class... A> void create_bat_voltage(A...) {}
template <class... A> void create_bat_percent_remaining(A...) {}
template <class... A> void create_bat_present(A...) {}
template <class... A> void create_bat_capacity(A...) {}
template <class... A> void create_bat_time_remaining(A...) {}
} // namespace attribute
} // namespace cluster::power_source
} // namespace esp_matter
