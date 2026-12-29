/* Tests the learning of the chain current (../main/battery_model.h) on a computer: simulated cells with their own
 * voltage curve, capacity, resistance, slow voltage recovery and ADC noise, strips with different currents, different
 * habits. After learning it compares the predicted with the simulated runtime, at half charge.
 *
 * c++ -std=c++17 -O2 -Wall -o /tmp/learn_sim learn_sim.cpp && /tmp/learn_sim
 *
 * The cell model is a plausible guess, not a measured cell: it shows that the calculation is right and stays sane, not
 * how exact a real board gets. Exit code 1 if a limit is exceeded. */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#define CONFIG_LK_CHAIN_CURRENT_MA 200
#define CONFIG_LK_BOOST_EFFICIENCY_PCT 90
#define CONFIG_LK_STANDBY_UA 300
#define CONFIG_LK_MCU_ON_UA 15000
#define CONFIG_LK_BATTERY_CAPACITY_MAH 3500
#include "../main/battery_model.h"
using namespace battery_model;

static uint32_t duty_ppm(int level) /* level_to_duty() with the default configuration */
{
    if (level == 0) return 0;
    const uint32_t full = 4095 * 50 / 100, floor_ = 19;
    uint32_t d = floor_ + (uint32_t)level * level * (full - floor_) / (254 * 254);
    return (uint32_t)(d * 1000000ULL / 4095);
}

struct Cell { /* what the board is really connected to */
    double cap = 3300, r0 = 0.15, chain = 700, eff = 0.87, base = 17, standby = 0.4, noise = 6, offset = 0;
    double q = 1, u1 = 0, u2 = 0; /* charge level, slow voltages */
    static double ocv(double q)
    {
        static const double t[][2] = {{0, 3000}, {.03, 3250}, {.06, 3380}, {.1, 3470}, {.2, 3580}, {.3, 3640}, {.4, 3690},
                                      {.5, 3760}, {.6, 3850}, {.7, 3940}, {.8, 4020}, {.9, 4090}, {1, 4190}};
        for (int i = 1; i < 13; i++)
            if (q <= t[i][0]) return t[i-1][1] + (t[i][1] - t[i-1][1]) * (q - t[i-1][0]) / (t[i][0] - t[i-1][0]);
        return 4190;
    }
    double v(double ma) const { return ocv(q) - r0 * ma - u1 - u2 + offset; }
    double current(uint32_t ppm) const
    {
        double ma = standby;
        for (int i = 0; i < 4 && ppm; i++) ma = base + chain * ppm / 1e6 * 4500 / (v(ma) * eff);
        return ma;
    }
    void step(double s, double ma)
    {
        q -= ma * s / 3600 / cap;
        u1 += (0.05 * ma - u1) * (1 - exp(-s / 300));
        u2 += (0.06 * ma - u2) * (1 - exp(-s / 3000));
    }
};

struct Board { /* the glue in battery.cpp */
    double chain = CONFIG_LK_CHAIN_CURRENT_MA, weight = 0; int r = 300; bool r_learned = false;
    ChainLearner l; int updates = 0; double first_h = -1, start_h = 0;
    bool off_low = false;
};

static std::mt19937 g_rng(1);
using Habit = std::function<int(double)>; /* time in h -> level 0..254 */

static double noisy(double v, double n) { std::normal_distribution<double> d(0, n); return floor((v + d(g_rng)) / 2) * 2; }

/* One discharge from q until the reserve or max_h; returns hours */
static double run(Cell &c, Board &b, const Habit &habit, double max_h, bool learn, bool verbose = false)
{
    c.u1 = -0.05 * 400; c.u2 = -0.06 * 400; /* just unplugged from the charger */
    const double dt = 10; double t = 0, next = 0; uint32_t ppm = 0; double rest = 0; bool fresh = false;
    if (learn) { ppm = b.off_low ? 0 : duty_ppm(habit(0)); b.l.start(0, ppm, noisy(c.v(c.current(ppm)), c.noise), b.chain, b.weight); }
    for (; t < max_h * 3600; t += dt) {
        uint32_t want = b.off_low ? 0 : duty_ppm(habit(t / 3600));
        bool measure = t >= next;
        if (want != ppm) {
            if (!ppm) { rest = noisy(c.v(c.current(0)), c.noise); fresh = true; }
            ppm = want; measure = true;
            if (learn) b.l.account(t, ppm);
        }
        double ma = c.current(ppm);
        if (measure) {
            if (t >= next) next = t + 60;
            double v = noisy(c.v(ma), c.noise);
            if (fresh && ppm >= 100000 && learn) {
                int i = (int)(battery_ma(ppm, v, b.chain) - 0.3), drop = (int)(rest - v);
                if (drop >= 15 && drop <= 600 && i > 0) { int r = drop * 1000 / i; b.r = b.r_learned ? (b.r + r) / 2 : r; b.r_learned = true; }
            }
            fresh = false;
            if (learn) {
                b.l.account(t, ppm);
                if (b.l.sample(t, v, b.chain, b.r)) {
                    double old = b.chain; b.chain = b.l.chain_ma(); b.weight = b.l.weight(); int r0 = b.r;
                    if (b.r_learned) b.r = (int)fmin(5000, fmax(10, rescale_r(b.r, b.l.mean_lit_ppm(), v, old, b.chain) + 0.5));
                    if (!b.updates++) b.first_h = t / 3600;
                    if (verbose) printf("    %5.1f h  this run %4.0f mA over %2.0f %%  now %4.0f mA  R %d -> %d\n", t / 3600, b.l.result_ma(), b.l.result_permille() / 10, b.chain, r0, b.r);
                }
            }
            if (soc_permille(rest_mv(ppm, v, b.chain, b.r)) <= 100 && ppm) { b.off_low = true; if (!learn) break; }
        }
        c.step(dt, ma);
        if (c.q <= 0.02) break;
    }
    b.l.stop();
    return t / 3600;
}

/* Prediction at half charge against the simulated time until the reserve; returns predicted / real */
static double check(Cell c, Board b, int level)
{
    c.u1 = c.u2 = 0; c.q = 1; b.off_low = false;
    Board probe = b; Cell cc = c;
    uint32_t ppm = duty_ppm(level); double half = 0, pred = 0, t = 0;
    for (; t < 3000 * 3600.0; t += 30) {
        double ma = cc.current(ppm), v = cc.v(ma), soc = soc_permille(rest_mv(ppm, v, probe.chain, probe.r));
        if (!half && soc <= 500) { half = t; pred = CONFIG_LK_BATTERY_CAPACITY_MAH * (soc - 100) / 1000 / battery_ma(ppm, v, probe.chain); }
        if (soc <= 100) break;
        cc.step(30, ma);
    }
    return pred / ((t - half) / 3600);
}

static int g_fail = 0;
static void test(const char *name, Cell c, const Habit &h, int level, double lo, double hi, int runs = 1, double max_h = 2000, bool verbose = false, double other_ma = 0)
{
    double worst_lo = 9, worst_hi = 0, first = 0, chain = 0, r = 0; int none = 0; const int n = verbose ? 1 : 20;
    double before = check(c, Board(), level);
    for (int i = 0; i < n; i++) {
        g_rng.seed(i + 1); Board b;
        if (other_ma) { Cell cc = c; cc.chain = other_ma; run(cc, b, h, max_h, true, verbose); } /* another strip before */
        for (int k = 0; k < runs; k++) { Cell cc = c; b.off_low = false; run(cc, b, h, max_h, true, verbose); }
        if (!b.updates) { none++; }
        double q = check(c, b, level);
        worst_lo = fmin(worst_lo, q); worst_hi = fmax(worst_hi, q); first += b.first_h / n; chain += b.chain / n; r += b.r / (double)n;
    }
    bool ok = worst_lo >= lo && worst_hi <= hi; g_fail += !ok;
    printf("%-44s before %5.2f  after %4.2f..%4.2f  chain %4.0f mA  R %4.0f  first %5.1f h  none %d/%d %s\n", name, before, worst_lo, worst_hi, chain, r, first, none, n, ok ? "" : "  <-- LIMIT");
}

int main(int argc, char **argv)
{
    /* the integer curve of 0.3.1 and the new one give the same percentage */
    for (int mv = 3000; mv <= 4300; mv++) {
        static const struct { int mv; int pct; } t[] = {{4200, 100}, {4100, 90}, {4000, 78}, {3900, 65}, {3800, 50}, {3700, 35}, {3600, 20}, {3500, 10}, {3400, 5}, {3300, 0}};
        int old = mv >= 4200 ? 100 : 0;
        if (mv < 4200) for (int i = 1; i < 10; i++) if (mv >= t[i].mv) { old = t[i].pct + (t[i-1].pct - t[i].pct) * (mv - t[i].mv) / (t[i-1].mv - t[i].mv); break; }
        if (old != (int)(soc_permille(mv) / 10 + 1e-6)) { printf("curve differs at %d mV\n", mv); g_fail++; }
    }
    auto always = [](int l) { return [l](double) { return l; }; };
    auto evening = [](int l) { return [l](double h) { double d = fmod(h + 12, 24); return d >= 17 && d < 22 ? l : 0; }; };
    auto mixed = [](double h) { double d = fmod(h, 24); return d < 0.2 ? 0 : d < 2 ? 254 : d < 5 ? 128 : d < 9 ? 60 : 0; };
    auto party = [](double h) { double m = fmod(h * 60, 40); return m < 10 ? 254 : m < 20 ? 90 : m < 30 ? 0 : 180; };
    bool v = argc > 1;
    printf("predicted / simulated runtime at half charge (1 = right), 20 noise patterns each\n");
    for (double ma : {60., 200., 700., 1800.}) {
        Cell c; c.chain = ma; char n[80];
        snprintf(n, sizeof n, "strip %4.0f mA, always on at 50 %%", ma); test(n, c, always(128), 128, 0.6, 1.5, 1, 2000, v);
        /* 60 mA for 5 h a day are too little against the unknown standby current: the default stays */
        snprintf(n, sizeof n, "strip %4.0f mA, evenings 5 h at 50 %%", ma); test(n, c, evening(128), 128, ma < 100 ? 0.5 : 0.6, 1.5, 1, 2000, v);
        snprintf(n, sizeof n, "strip %4.0f mA, mixed, checked at 100 %%", ma); test(n, c, mixed, 254, 0.6, 1.5, 1, 2000, v);
    }
    { Cell c; test("changes every 10 min (never calm)", c, party, 128, 0.0, 9, 1, 2000, v); }
    { Cell c; test("always on at 1 % (nothing to learn)", c, always(3), 3, 0.6, 1.5, 1, 2000, v);
      test("  the same, checked at 50 %", c, always(3), 128, 0.6, 3.2, 1, 2000, v); }
    { Cell c; c.standby = 3; test("standby 3 mA instead of 0.3, evenings", c, evening(128), 128, 0.6, 1.5, 1, 2000, v); }
    { Cell c; c.r0 = 0.6; test("bad cell contact 0.6 Ohm, always on", c, always(128), 128, 0.6, 1.5, 1, 2000, v); }
    { Cell c; c.cap = 2500; test("cell with 2500 mAh, always on", c, always(128), 128, 0.6, 1.5, 1, 2000, v); }
    { Cell c; c.offset = 30; test("ADC reads 30 mV too much, always on", c, always(128), 128, 0.6, 1.5, 1, 2000, v); }
    { Cell c; c.offset = -30; test("ADC reads 30 mV too little, evenings", c, evening(128), 128, 0.6, 1.5, 1, 2000, v); }
    { Cell c; c.noise = 20; test("very noisy ADC (20 mV), evenings", c, evening(128), 128, 0.6, 1.5, 1, 2000, v); }
    { Cell c; c.chain = 200; test("1800 mA strip replaced by 200 mA", c, always(128), 128, 0.6, 1.5, 1, 2000, v, 1800); }
    { Cell c; c.chain = 1800; test("200 mA strip replaced by 1800 mA", c, evening(128), 128, 0.6, 1.5, 1, 2000, v, 200); }
    { Cell c; test("only 6 h on battery at a time, 5 times", c, always(128), 128, 0.0, 9, 5, 6, v); }
    { Cell c; test("three full discharges, evenings", c, evening(128), 128, 0.6, 1.5, 3, 2000, v); }
    { Cell c; c.chain = 0; test("no strip connected, 'on' at 50 %", c, always(128), 128, 0.0, 99, 1, 2000, v); }
    { Cell c; c.standby = 20; test("strip always off, standby 20 mA", c, always(0), 128, 0.0, 99, 1, 2000, v); }
    printf(g_fail ? "%d FAILED\n" : "all within limits\n", g_fail);
    return g_fail != 0;
}
