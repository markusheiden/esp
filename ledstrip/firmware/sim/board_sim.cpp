/* Simulated board for the real battery.cpp and light_driver.cpp: cell, charger, boost converter, strip, ADC noise, a
 * user with habits, USB, restarts. It checks what the firmware learns (chain current, resistance), the remaining
 * runtime and charge level it reports, and when it dims or switches off. Start it with run.sh.
 *
 * The cells are plausible guesses, not measured ones: the simulation shows that the calculation is right and stays
 * sane, not how exact a real board gets. */
#include "app_priv.h"
#include "battery_probe.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <random>
#include <string>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

/* ---------------------------------------------------------------- What the board is really made of */

struct Hardware {
    double chain_ma = 700;    /* strip at 100 % duty */
    double capacity = 3300;   /* mAh, the firmware assumes LK_BATTERY_CAPACITY_MAH */
    double r_ohm = 0.15;      /* cell, holder, Q3, trace */
    double slow1 = 0.05, slow2 = 0.06; /* Ohm, sag that builds up in 5 and 50 min */
    double efficiency = 0.87, base_ma = 17, standby_ma = 0.4;
    double noise_mv = 5, offset_mv = 0, gain = 1; /* ADC */
    int cell = 0;
};

/* Open-circuit voltage at 0, 5, 10, 20, 30 .. 100 % */
static const double k_charge[12] = {0, .05, .1, .2, .3, .4, .5, .6, .7, .8, .9, 1};
static const double k_cells[4][12] = {
    {3000, 3330, 3470, 3580, 3640, 3690, 3760, 3850, 3940, 4020, 4090, 4190},
    {2950, 3230, 3370, 3480, 3560, 3630, 3700, 3800, 3890, 3980, 4065, 4185},
    {3200, 3450, 3560, 3630, 3680, 3720, 3770, 3850, 3930, 4010, 4090, 4200},
    {3300, 3400, 3500, 3600, 3667, 3733, 3800, 3877, 3938, 4017, 4100, 4200},
};

enum Action { OFF, ON, USB_IN, USB_OUT, RESET, IDENTIFY, IDENTIFY_END, OTHER_STRIP };
struct Event {
    double t;
    Action what;
    double value = 0; /* Matter level or strip current */
};

struct Report { /* a remaining runtime, compared with the simulated one */
    double t, ratio;
};

/* Everything that survives a restart. Every start of the firmware runs in its own process, so that its variables are
 * fresh; this block is shared memory. */
struct World {
    double t, charge, sag1, sag2, strip_ma;
    bool usb, matter_on;
    int matter_level;
    char nvs[64];
    size_t nvs_len;
    size_t next_event;
    /* results */
    Probe last;
    int stores, cap_releases, reports;
    int bad;               /* values outside the allowed range, crashes */
    int early_off;         /* switched off with > 35 % left */
    double highest_off;    /* highest real charge at a switch-off, % */
    int during_fade;       /* measured Vbat while the load was changing */
    double usb_delay;      /* longest time until the USB pads followed plugging in or unplugging, s */
    int level_n, level_wrong; /* charge levels reported on battery; more than 10 points off the possible one */
    double level_sum, level_worst;         /* off what the firmware's voltage curve gives for the unloaded cell */
    double level_real_sum, level_real_worst; /* off the real charge: also the error of that curve and of the ADC */
    Report report[8000];
};
static World *w;
static Hardware hw;
static std::vector<Event> events;
static std::mt19937 rng;
static double t_end, t_boot;
static bool verbose = false;

/* ---------------------------------------------------------------- Physics */

static bool boost_on = false, identifying = false, reset_pressed = false;
static double fade_from = 0, fade_to = 0, fade_t0 = 0, fade_t1 = 0; /* PWM duty 0..4095 */

static double cell_mv(double charge)
{
    const double *mv = k_cells[hw.cell];
    if (charge <= 0) {
        return mv[0] - 500 * fmin(1, -charge * 20);
    }
    for (int i = 1; i < 12; i++) {
        if (charge <= k_charge[i]) {
            return mv[i - 1] + (mv[i] - mv[i - 1]) * (charge - k_charge[i - 1]) / (k_charge[i] - k_charge[i - 1]);
        }
    }
    return mv[11];
}

static double duty_at(double t)
{
    if (t >= fade_t1) {
        return fade_to;
    }
    return fade_from + (fade_to - fade_from) * (t - fade_t0) / (fade_t1 - fade_t0);
}

/* Current of the board; the boost converter takes more when the voltage is lower */
static double load_ma(double duty, bool boost, double charge, double sag_mv, double charger_ma)
{
    if (!boost) {
        return hw.standby_ma;
    }
    double i = hw.base_ma;
    for (int k = 0; k < 4; k++) {
        double v = cell_mv(charge) - sag_mv - hw.r_ohm * (i - charger_ma);
        i = hw.base_ma + w->strip_ma * duty / 4095 * 4500 / (fmax(v, 2500) * hw.efficiency);
    }
    return i;
}

static double charger_ma()
{
    return w->usb && w->charge < 1 && cell_mv(w->charge) - w->sag1 - w->sag2 < 4195 ? 590 : 0;
}

static double vbat_mv()
{
    double sag = w->sag1 + w->sag2, in = charger_ma();
    double v = cell_mv(w->charge) - sag - hw.r_ohm * (load_ma(duty_at(w->t), boost_on, w->charge, sag, in) - in);
    return w->usb ? fmin(v, 4210) : v;
}

static void slow_sag(double &s1, double &s2, double ma, double dt)
{
    s1 += (hw.slow1 * ma - s1) * (1 - exp(-dt / 300));
    s2 += (hw.slow2 * ma - s2) * (1 - exp(-dt / 3000));
}

static void advance(double to)
{
    while (w->t < to - 1e-9) {
        double dt = fmin(w->t < fade_t1 ? 0.1 : 5, to - w->t), in = charger_ma();
        double ma = load_ma(duty_at(w->t + dt / 2), boost_on, w->charge, w->sag1 + w->sag2, in) - in;
        w->charge = fmin(1, w->charge - ma * dt / 3600 / hw.capacity);
        slow_sag(w->sag1, w->sag2, ma, dt);
        w->t += dt;
    }
}

/* How long the chain really stays on at the present duty until the firmware's reserve is reached */
static double real_runtime_s()
{
    double q = w->charge, s1 = w->sag1, s2 = w->sag2, t = 0;
    const double dt = 60;
    uint32_t ppm = (uint32_t)(fade_to * 1e6 / 4095);
    for (; t < 5000 * 3600.; t += dt) {
        double i = load_ma(fade_to, true, q, s1 + s2, 0);
        double v = cell_mv(q) - s1 - s2 - hw.r_ohm * i;
        if (q <= 0 || probe_percent(ppm, v * hw.gain + hw.offset_mv) <= CONFIG_LK_RESERVE_PCT) {
            break;
        }
        q -= i * dt / 3600 / hw.capacity;
        slow_sag(s1, s2, i, dt);
    }
    return t;
}

/* ---------------------------------------------------------------- ESP-IDF and Matter, connected to that board */

void sim_log(char level, const char *tag, const char *fmt, ...)
{
    char s[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(s, sizeof(s), fmt, a);
    va_end(a);
    if (strstr(s, "Battery inhibit ACTIVE")) {
        w->highest_off = fmax(w->highest_off, 100 * w->charge);
        w->early_off += w->charge > 0.35;
    }
    if (strstr(s, "Brightness cap") && strstr(s, "-> 100%")) {
        w->cap_releases++;
    }
    if (verbose && !strstr(s, "Vbat=")) {
        printf("%8.2f h  %3.0f %%  %c %s: %s\n", w->t / 3600, 100 * w->charge, level, tag, s);
    }
}

esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t, int channel, int *raw)
{
    std::normal_distribution<double> noise(0, hw.noise_mv / 2);
    w->during_fade += channel == CONFIG_LK_GPIO_VBAT_SENSE && boost_on && (w->t < fade_t1 || identifying);
    *raw = channel == CONFIG_LK_GPIO_VBAT_SENSE   ? (int)((vbat_mv() * hw.gain + hw.offset_mv) / 2 + noise(rng))
           : channel == CONFIG_LK_GPIO_VBUS_SENSE ? (w->usb ? 2500 : 0)
                                                  : 0;
    return ESP_OK;
}

esp_err_t gpio_set_level(int gpio, int level)
{
    if (gpio == CONFIG_LK_GPIO_BOOST_EN) {
        boost_on = level;
    }
    return ESP_OK;
}

int gpio_get_level(int gpio)
{
    bool charging = charger_ma() > 0;
    return gpio == CONFIG_LK_GPIO_CHG_STAT ? !charging : charging;
}

static uint32_t s_duty = 0;
esp_err_t ledc_set_duty(int, int, uint32_t duty) { s_duty = duty; return ESP_OK; }
uint32_t ledc_get_duty(int, int) { return (uint32_t)(duty_at(w->t) + 0.5); }
static void set_fade(double from, double to, double s)
{
    fade_from = from;
    fade_to = to;
    fade_t0 = w->t;
    fade_t1 = w->t + s;
}
esp_err_t ledc_update_duty(int, int) { set_fade(s_duty, s_duty, 0); return ESP_OK; }
esp_err_t ledc_fade_stop(int, int) { double d = duty_at(w->t); set_fade(d, d, 0); return ESP_OK; }
esp_err_t ledc_set_fade_time_and_start(int, int, uint32_t duty, uint32_t ms, int)
{
    set_fade(duty_at(w->t), duty, ms / 1000.0);
    return ESP_OK;
}

static bool usb_pads_on = false;
static double usb_t = 0; /* last plugged in or unplugged */
void usb_serial_jtag_ll_phy_enable_pad(bool on) { usb_pads_on = on; }

void vTaskDelay(int ms) { advance(w->t + ms / 1000.0); }

struct SimTimer {
    void (*callback)(void *);
    double period, next;
    bool active;
};
static std::vector<SimTimer *> timers;
int64_t esp_timer_get_time() { return (int64_t)((w->t - t_boot) * 1e6) + 1; }
int sim_stack_locks = 0;
static bool matter_running = false;
esp_err_t esp_timer_create(const esp_timer_create_args_t *a, esp_timer_handle_t *h)
{
    *h = new SimTimer{a->callback, 0, 0, false};
    timers.push_back(*h);
    if (matter_running && !sim_stack_locks) { /* the worst moment for a command in the Matter thread */
        light_driver_set_level(w->matter_level > 1 ? w->matter_level - 1 : 2);
        light_driver_set_level(w->matter_level);
    }
    return ESP_OK;
}
static esp_err_t start_timer(esp_timer_handle_t h, uint64_t us, bool periodic)
{
    if (h->active) {
        return ESP_ERR_INVALID_STATE;
    }
    h->period = periodic ? us / 1e6 : 0;
    h->next = w->t + (us + 20) / 1e6; /* never early */
    h->active = true;
    return ESP_OK;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t h, uint64_t us) { return start_timer(h, us, false); }
esp_err_t esp_timer_start_periodic(esp_timer_handle_t h, uint64_t us) { return start_timer(h, us, true); }
esp_err_t esp_timer_stop(esp_timer_handle_t h) { h->active = false; return ESP_OK; }

esp_err_t nvs_get_i32(nvs_handle_t, const char *, int32_t *) { return ESP_FAIL; }
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *data, size_t *len)
{
    if (!w->nvs_len || w->nvs_len > *len) {
        return ESP_FAIL;
    }
    memcpy(data, w->nvs, *len = w->nvs_len);
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *data, size_t len)
{
    if (len > sizeof(w->nvs)) {
        abort();
    }
    memcpy(w->nvs, data, w->nvs_len = len);
    w->stores++;
    return ESP_OK;
}

static std::vector<std::pair<void (*)(intptr_t), intptr_t>> work;
int chip::DeviceLayer::PlatformManager::ScheduleWork(void (*f)(intptr_t), intptr_t arg) { work.push_back({f, arg}); return 0; }
chip::DeviceLayer::PlatformManager &chip::DeviceLayer::PlatformMgr() { static PlatformManager m; return m; }
static void run_work()
{
    while (!work.empty()) {
        auto x = work.front();
        work.erase(work.begin());
        x.first(x.second);
    }
}

using namespace chip::app::Clusters;
esp_err_t esp_matter::attribute::get_val(uint16_t, uint32_t cluster, uint32_t, esp_matter_attr_val_t *v)
{
    *v = cluster == LevelControl::Id ? esp_matter_enum8(w->matter_level) : esp_matter_bool(w->matter_on);
    return ESP_OK;
}

esp_err_t esp_matter::attribute::update(uint16_t, uint32_t cluster, uint32_t id, esp_matter_attr_val_t *v)
{
    static double next_report = 0;
    if (cluster == OnOff::Id) {
        w->matter_on = v->val.b;
        light_driver_set_power(v->val.b);
    } else if (cluster == PowerSource::Id && id == PowerSource::Attributes::BatPercentRemaining::Id && !w->usb) {
        double off = v->val.u8 / 2.0 - probe_percent(0, cell_mv(w->charge) * hw.gain + hw.offset_mv);
        double real = v->val.u8 / 2.0 - 100 * w->charge;
        w->level_n++;
        w->level_sum += fabs(off);
        w->level_wrong += fabs(off) > 10;
        w->level_worst = fabs(off) > fabs(w->level_worst) ? off : w->level_worst;
        w->level_real_sum += fabs(real);
        w->level_real_worst = fabs(real) > fabs(w->level_real_worst) ? real : w->level_real_worst;
    } else if (cluster == PowerSource::Id && id == PowerSource::Attributes::BatTimeRemaining::Id && !v->null &&
               light_driver_load_ppm() > 0 && !identifying && w->t >= fade_t1 && w->t >= next_report &&
               probe().learned && w->reports < 8000) {
        double real = real_runtime_s();
        if (real > 2 * 3600) {
            w->report[w->reports++] = {w->t, v->val.u32 / real};
            next_report = w->t + 3600;
        }
    }
    return ESP_OK;
}

/* ---------------------------------------------------------------- One start of the firmware */

/* Matter fades on, off and to a level in steps */
static std::vector<Event> ramp;
static void press(const Event &e)
{
    switch (e.what) {
    case OFF:
        ramp.clear();
        for (int i = 1; w->matter_on && i <= 10; i++) {
            ramp.push_back({w->t + i * 0.05, i < 10 ? ON : OFF, fmax(1, w->matter_level * (10 - i) / 10)});
        }
        break;
    case ON:
        if (light_driver_is_inhibited()) {
            break;
        }
        ramp.clear();
        w->matter_level = (int)e.value;
        if (w->matter_on) {
            ramp.push_back({w->t, ON, e.value});
            break;
        }
        light_driver_set_level(1);
        w->matter_on = true;
        light_driver_set_power(true);
        for (int i = 1; i <= 10; i++) {
            ramp.push_back({w->t + i * 0.05, ON, fmax(1, w->matter_level * i / 10)});
        }
        break;
    case USB_IN: w->usb = true; usb_t = w->t; break;
    case USB_OUT: w->usb = false; usb_t = w->t; break;
    case RESET: reset_pressed = true; break;
    case IDENTIFY: identifying = true; light_driver_identify_start(); break;
    case IDENTIFY_END: light_driver_identify_stop(); identifying = false; break;
    case OTHER_STRIP: w->strip_ma = e.value; break;
    }
}

static void run_firmware(int start)
{
    t_boot = w->t;
    rng.seed(1000 + start);
    ESP_ERROR_CHECK(light_driver_init()); /* same order as app_main() */
    advance(w->t + 1.4);
    ESP_ERROR_CHECK(battery_init());
    matter_running = true;
    light_driver_apply_from_matter(1);
    ESP_ERROR_CHECK(battery_start(1));
    run_work();
    while (w->t < t_end && !reset_pressed && w->bad == 0) {
        double next = fmin(t_end, w->t + 60);
        SimTimer *timer = nullptr;
        for (SimTimer *x : timers) {
            if (x->active && x->next < next) {
                next = x->next;
                timer = x;
            }
        }
        bool step = !ramp.empty() && ramp[0].t < next;
        next = step ? ramp[0].t : next;
        bool event = w->next_event < events.size() && events[w->next_event].t < next;
        next = event ? events[w->next_event].t : next;
        advance(next);
        if (usb_pads_on != w->usb) {
            w->usb_delay = fmax(w->usb_delay, w->t - usb_t);
        }
        if (event) {
            press(events[w->next_event++]);
        } else if (step) {
            Event e = ramp[0];
            ramp.erase(ramp.begin());
            light_driver_set_level((uint8_t)e.value);
            if (e.what == OFF) {
                w->matter_on = false;
                light_driver_set_power(false);
            }
        } else if (timer) {
            timer->active = timer->period > 0;
            timer->next = w->t + timer->period;
            timer->callback(nullptr);
        }
        run_work();
        w->last = probe();
        const Probe &p = w->last;
        w->bad += !(p.chain_ma >= 10 && p.chain_ma <= 4000 && p.base_ma >= 5 && p.base_ma <= 50 && p.r_mohm >= 10 &&
                    p.r_mohm <= 10000) || w->charge < -0.02;
    }
}

static void simulate(double days, double charge)
{
    t_end = days * 86400;
    memset(w, 0, sizeof(*w));
    w->charge = charge;
    w->matter_level = 254;
    w->strip_ma = hw.chain_ma;
    std::stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) { return a.t < b.t; });
    for (int start = 0; w->t < t_end - 1 && !w->bad; start++) {
        fflush(stdout);
        pid_t child = fork();
        if (child == 0) {
            run_firmware(start);
            fflush(stdout);
            _exit(0);
        }
        int status = 0;
        waitpid(child, &status, 0);
        w->bad += child < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0;
    }
}

/* Reported / real runtime after the first quarter: percentile 0..1, 0 = nothing learned */
static double runtime_ratio(double percentile)
{
    std::vector<double> r;
    for (int i = 0; i < w->reports; i++) {
        if (w->report[i].t > t_end / 4) {
            r.push_back(w->report[i].ratio);
        }
    }
    std::sort(r.begin(), r.end());
    return r.empty() ? 0 : r[std::min(r.size() - 1, (size_t)(percentile * r.size()))];
}

/* The firmware can only learn currents relative to the capacity and efficiency it assumes */
static double expected_ma()
{
    return w->strip_ma * CONFIG_LK_BATTERY_CAPACITY_MAH / hw.capacity * CONFIG_LK_BOOST_EFFICIENCY_PCT / 100 /
           hw.efficiency;
}

static bool level_ok()
{
    return w->level_sum <= 5 * w->level_n && w->level_wrong <= 0.05 * w->level_n && w->level_real_sum <= 20 * w->level_n;
}

/* up to one check interval, then 1 s without pull-up (usb_connect) */
static bool usb_ok() { return w->usb_delay < CONFIG_LK_USB_CHECK_INTERVAL_S + 1.5; }

/* ---------------------------------------------------------------- Scenarios with limits */

enum Special { NONE, EVENINGS_FIRST /* 10 days with bright evenings before the rest */, ALWAYS_USB,
               CELL_OUT, /* the other strip while lit, with the cell taken out */
               NEW_BOARD /* first use dimmed, then switched on on USB and unplugged while lit */ };
struct Scenario {
    const char *name;
    double chain_ma, r_ohm, base_ma;
    int charge_every_d;       /* charged fully every so many days */
    std::vector<Event> day;   /* t in hours after charging, repeated every repeat_h */
    double repeat_h;
    double other_strip_ma;    /* connected after 20 of 40 days, 0 = never */
    Special special;
    double current_off;       /* limit: learned / expected current at most this factor off */
    double runtime_off;       /* limit: the same for the median of the remaining runtime */
    double off_charge;        /* limit: never switched off above this real charge in % */
    bool learns = true;
};

static const Scenario k_scenarios[] = {
    {"evenings", 700, .15, 17, 5, {{0, ON, 180}, {5, OFF}}, 24, 0, NONE, 1.25, 1.2, 25},
    {"full-brightness", 1000, .30, 17, 2, {{0, ON, 254}}, 48, 0, NONE, 1.3, 1.25, 20},
    {"until-empty", 850, .30, 17, 2, {{0, ON, 254}}, 48, 0, NONE, 1.3, 1.3, 20},
    {"strong-strip", 1800, .20, 17, 2, {{0, ON, 200}, {3, OFF}}, 24, 0, NONE, 1.4, 1.3, 25},
    {"always-dim", 200, .15, 17, 5, {{0, ON, 50}}, 120, 0, NONE, 1.5, 1.2, 25},
    {"evenings-then-dim", 200, .15, 17, 5, {{0, ON, 50}}, 120, 0, EVENINGS_FIRST, 1.3, 1.2, 25},
    {"evenings-then-dimmer", 700, .15, 25, 5, {{0, ON, 40}}, 120, 0, EVENINGS_FIRST, 1.5, 1.25, 25},
    {"high-base-current", 200, .15, 40, 5, {{0, ON, 25}}, 120, 0, EVENINGS_FIRST, 2.1, 1.25, 25},
    {"one-hour-a-day", 700, .15, 17, 1, {{0, ON, 160}, {1, OFF}}, 24, 0, NONE, 1.3, 1.35, 25},
    {"weak-hour-a-day", 60, .15, 17, 1, {{0, ON, 160}, {1, OFF}}, 24, 0, NONE, 2.2, 1.5, 25}, /* 1 % a day: hardly visible */
    {"dim-then-bright", 700, .15, 17, 1, {{0, ON, 80}, {3, ON, 254}, {7, OFF}}, 24, 0, NONE, 1.3, 1.25, 25},
    {"bright-then-dim", 700, .15, 17, 1, {{0, ON, 254}, {1, ON, 80}, {11, OFF}}, 24, 0, NONE, 1.3, 1.3, 25},
    {"weaker-strip-dim", 700, .15, 17, 10, {{0, ON, 80}, {4, OFF}}, 24, 200, NONE, 1.7, 1.3, 25},
    {"weakest-strip", 1800, .15, 17, 5, {{0, ON, 128}, {4, OFF}}, 24, 60, NONE, 1.7, 1.3, 25},
    {"strip-and-cell-out", 200, .25, 17, 20, {{0, ON, 180}, {5, OFF}}, 24, 1500, CELL_OUT, 1.4, 1, 25},
    {"very-strong-strip", 1800, .35, 17, 3, {{0, ON, 254}, {2, OFF}}, 24, 0, NONE, 1.5, 1.4, 25},
    {"strong-strip-all-day", 1800, .45, 17, 2, {{0, ON, 254}}, 48, 0, NONE, 1.5, 1.4, 35},
    {"new-board", 1800, .15, 17, 40, {}, 240, 0, NEW_BOARD, 2, 1, 30},
    {"weak-cell-on-usb", 1100, .30, 17, 40, {{0, ON, 254}}, 1, 0, ALWAYS_USB, 1, 1, 60, false},
    {"stronger-strip", 200, .15, 17, 5, {{0, ON, 128}, {4, OFF}}, 24, 700, NONE, 1.4, 1.3, 25},
};

static bool run_scenario(const Scenario &s)
{
    hw = Hardware();
    hw.chain_ma = s.chain_ma;
    hw.r_ohm = s.r_ohm;
    hw.base_ma = s.base_ma;
    events.clear();
    const double days = s.special == NEW_BOARD ? 3 : 40, h = 3600;
    if (s.special == NEW_BOARD) {
        events = {{600, ON, 10}, {28 * h, OFF}, {29 * h, USB_IN}, {37 * h, ON, 227}, {38 * h, USB_OUT}};
    }
    for (int d = 0; d < days && s.special != NEW_BOARD; d += s.charge_every_d) {
        double t0 = d * 86400 + 600;
        events.push_back({t0, OFF});
        events.push_back({t0 + 1, USB_IN});
        if (s.special != ALWAYS_USB) {
            events.push_back({t0 + 9 * h, USB_OUT});
        }
        bool evenings = s.special == EVENINGS_FIRST && d < 10;
        const std::vector<Event> evening = {{0, ON, 200}, {5, OFF}};
        for (double t = t0 + 10 * h; t < t0 + (s.charge_every_d * 24 - 1) * h; t += (evenings ? 24 : s.repeat_h) * h) {
            for (const Event &e : evenings ? evening : s.day) {
                if (t + e.t * h < t0 + s.charge_every_d * 24 * h) {
                    events.push_back({t + e.t * h, e.what, e.value});
                }
            }
        }
    }
    if (s.other_strip_ma > 0) {
        double t = days / 2 * 86400;
        if (s.special == CELL_OUT) {
            t += 600 + 11 * h; /* lit for one hour */
            events.push_back({t + 1, RESET});
        }
        events.push_back({t, OTHER_STRIP, s.other_strip_ma});
    }
    simulate(days, s.special == ALWAYS_USB ? 0.1 : s.special == NEW_BOARD ? 0.9 : 0.5);
    /* after a change of the strip only the last quarter counts */
    std::vector<double> r;
    for (int i = 0; i < w->reports; i++) {
        if (w->report[i].t > t_end * (s.other_strip_ma > 0 ? 0.75 : 0.25)) {
            r.push_back(w->report[i].ratio);
        }
    }
    std::sort(r.begin(), r.end());
    double runtime = r.empty() ? 0 : r[r.size() / 2], current = w->last.chain_ma / expected_ma();
    bool ok = w->bad == 0 && w->last.learned == s.learns && w->highest_off < s.off_charge &&
              w->cap_releases < (s.special == ALWAYS_USB ? 500 : 50) && w->during_fade == 0 &&
              (w->last.r_mohm < 2.5 * 1000 * s.r_ohm || s.special == NEW_BOARD /* only estimated */) && level_ok() &&
              fabs(w->level_worst) <= 20 && usb_ok();
    if (s.learns) {
        ok = ok && fabs(log(current)) < log(s.current_off);
    }
    if (s.learns && s.special != CELL_OUT && s.special != NEW_BOARD) { /* there: empty before the last quarter */
        ok = ok && runtime > 0 && fabs(log(runtime)) < log(s.runtime_off);
    }
    printf("%-22s current %4.0f mA (expected %4.0f)  R %3.0f mOhm  runtime x%.2f  off at <= %2.0f %%  dimming ended %2d "
           "times  charge level off by %.1f (%+3.0f), real %2.0f (%+3.0f)  %s\n", s.name, w->last.chain_ma,
           expected_ma(), w->last.r_mohm, runtime, w->highest_off, w->cap_releases,
           w->level_sum / fmax(1, w->level_n), w->level_worst, w->level_real_sum / fmax(1, w->level_n),
           w->level_real_worst, ok ? "ok" : "FAILED");
    return ok;
}

/* ---------------------------------------------------------------- Random boards, strips and habits, 30 days each */

static void random_board(int seed)
{
    std::mt19937 g(seed);
    auto u = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(g); };
    auto any_ma = [&] { return exp(u(log(60), log(2000))); };
    hw = Hardware();
    hw.chain_ma = any_ma();
    hw.capacity = u(2600, 3600);
    hw.r_ohm = u(.08, .45);
    hw.slow1 = u(.02, .06);
    hw.slow2 = u(.02, .07);
    hw.efficiency = u(.8, .93);
    hw.base_ma = u(12, 20);
    hw.standby_ma = u(.2, .8);
    hw.noise_mv = u(2, 8);
    hw.offset_mv = u(-25, 25);
    hw.gain = u(.993, 1.007);
    hw.cell = g() % 4;
    events.clear();
    const double days = 30, end = days * 86400, h = 3600;
    double level = u(20, 254);
    switch (seed % 5) {
    case 0: /* always on, switched on again when it was off */
        for (double t = 600; t < end; t += u(1.5, 2.5) * h) {
            events.push_back({t, ON, level});
        }
        break;
    case 1: /* evenings, mostly the same brightness */
        for (double t = 17 * h; t < end; t += 24 * h) {
            events.push_back({t + u(0, 1) * h, ON, g() % 3 ? level : u(20, 254)});
            events.push_back({t + u(2, 7) * h, OFF});
        }
        break;
    case 2: /* a few changes a day */
        for (double t = 600; t < end; t += u(.3, 12) * h) {
            events.push_back({t, g() % 3 ? ON : OFF, u(1, 254)});
        }
        break;
    case 3: /* an automation changes the brightness every hour */
        for (double t = 600; t < end; t += h) {
            events.push_back({t, ON, 30 + 200 * fabs(sin(t / 9000))});
        }
        break;
    case 4: /* anything from seconds to hours */
        for (double t = 600; t < end; t += exp(u(log(20), log(20000)))) {
            events.push_back({t, g() % 2 ? ON : OFF, u(1, 254)});
        }
        break;
    }
    bool full = g() % 2;
    for (double t = u(8, 90) * h; t < end; t += u(8, 90) * h) {
        events.push_back({t, USB_IN});
        t += (full ? u(4, 9) : u(.02, 3)) * h;
        events.push_back({t, USB_OUT});
    }
    for (double t = u(0, 200) * h; t < end; t += u(40, 400) * h) {
        events.push_back({t, RESET});
    }
    for (double t = u(0, 200) * h; t < end; t += u(40, 400) * h) {
        events.push_back({t, IDENTIFY});
        events.push_back({t + u(2, 90), IDENTIFY_END});
    }
    double charge = u(.3, 1);
    simulate(days, charge);
}

static bool random_boards(int from, int to, bool print)
{
    std::vector<double> medians;
    int n = 0, learned = 0, bad = 0, early = 0, pumping = 0, level_wrong = 0;
    for (int seed = from; seed <= to; seed++, n++) {
        random_board(seed);
        double median = runtime_ratio(.5);
        learned += w->last.learned;
        bad += w->bad > 0 || !usb_ok();
        early += w->early_off;
        pumping += w->cap_releases > 100;
        if (median > 0) {
            medians.push_back(median);
        }
        level_wrong += !level_ok();
        if (print) {
            printf("board %3d  strip %4.0f mA, learned %4.0f (expected %4.0f)  R %4.0f  runtime x%.2f (%.2f..%.2f)  stored "
                   "%d times  early off %d  dimming ended %d times  level off by %.1f (%+.0f, > 10 points %.0f %%), "
                   "real %.0f (%+.0f)%s\n", seed, w->strip_ma, w->last.chain_ma,
                   expected_ma(), w->last.r_mohm, median, runtime_ratio(.05), runtime_ratio(.95), w->stores,
                   w->early_off, w->cap_releases, w->level_sum / fmax(1, w->level_n), w->level_worst,
                   100. * w->level_wrong / fmax(1, w->level_n), w->level_real_sum / fmax(1, w->level_n),
                   w->level_real_worst, w->bad || !usb_ok() ? "  BAD" : "");
        }
    }
    if (medians.empty()) {
        return false;
    }
    std::sort(medians.begin(), medians.end());
    auto p = [&](double x) { return medians[std::min(medians.size() - 1, (size_t)(x * medians.size()))]; };
    bool ok = bad == 0 && learned > 0.95 * n && p(.05) > 0.72 && p(.95) < 1.35 && fabs(log(p(.5))) < log(1.07) &&
              early <= 0.025 * n && pumping <= 0.02 * n &&
              level_wrong <= 0.02 * n;
    printf("%d random boards: %d learned, runtime x%.2f (90 %% of the boards x%.2f..x%.2f), %d early switch-offs, "
           "%d with pumping brightness, %d with a wrong charge level, %d bad  %s\n", n, learned, p(.5), p(.05), p(.95),
           early, pumping, level_wrong, bad,
           ok ? "ok" : "FAILED");
    return ok;
}

int main(int argc, char **argv)
{
    w = (World *)mmap(nullptr, sizeof(World), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    if (w == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "-r" && argc > 3) {
        return !random_boards(atoi(argv[2]), atoi(argv[3]), true);
    }
    verbose = mode == "-v" && argc > 2;
    bool ok = true, found = false;
    for (const Scenario &s : k_scenarios) {
        if (!verbose || !strcmp(s.name, argv[2])) {
            ok &= run_scenario(s);
            found = true;
        }
    }
    if (!verbose) {
        ok &= random_boards(1, 200, false);
        printf("%s\n", ok ? "all within the limits" : "LIMIT EXCEEDED");
    }
    return !(ok && found);
}
