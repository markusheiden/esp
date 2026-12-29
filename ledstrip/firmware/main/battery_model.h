#pragma once
/*
 * Current model of the board and learning of the chain current from the discharge.
 * Pure calculation without ESP-IDF, so that sim/learn_sim.cpp can test it on a computer.
 *
 * The board cannot measure current. What it sees is how fast the charge level falls:
 *
 *   capacity x (charge level at the start - now) = base current x time + chain current x X
 *   X = sum of PWM duty x 4.5 V / (Vbat x efficiency) x time
 *
 * X is added up with the duty that was really set (dimming, LK_MAX_DUTY_PCT, weak-battery cap), piece by piece
 * between the load changes. The only unknown is the chain current at 100 % duty.
 *
 * Charge levels are only compared between calm phases (load unchanged for k_calm_s, averaged over about 10 min),
 * and lit with lit, dark with dark: the slow part of the voltage sag then cancels out. The longer the discharge,
 * the better the result, so it is refined every k_step_permille.
 */
#include <stdint.h>

namespace battery_model {

/* Li-ion open-circuit voltage curve (rough) -> charge level in per mille, 0..1000 */
inline double soc_permille(double mv)
{
    static const struct { int mv; int pm; } t[] = {
        {4200, 1000}, {4100, 900}, {4000, 780}, {3900, 650}, {3800, 500},
        {3700, 350}, {3600, 200}, {3500, 100}, {3400, 50}, {3300, 0},
    };
    if (mv >= t[0].mv) {
        return 1000;
    }
    for (unsigned i = 1; i < sizeof(t) / sizeof(t[0]); i++) {
        if (mv >= t[i].mv) {
            return t[i].pm + (t[i - 1].pm - t[i].pm) * (mv - t[i].mv) / (t[i - 1].mv - t[i].mv);
        }
    }
    return 0;
}

/* Battery current per mA of chain current: duty x P_out / (Vbat x eta) */
inline double chain_factor(uint32_t load_ppm, double vbat_mv)
{
    constexpr double k_vled_mv = 4500;
    if (vbat_mv < 2500) {
        vbat_mv = 2500;
    }
    return load_ppm / 1e6 * k_vled_mv * 100 / (vbat_mv * CONFIG_LK_BOOST_EFFICIENCY_PCT);
}

/* Average battery current in mA. load_ppm = PWM duty (1000000 = always on, 0 = chain off) */
inline double battery_ma(uint32_t load_ppm, double vbat_mv, double chain_ma)
{
    return load_ppm == 0 ? CONFIG_LK_STANDBY_UA / 1000.0
                         : CONFIG_LK_MCU_ON_UA / 1000.0 + chain_ma * chain_factor(load_ppm, vbat_mv);
}

/* Vbat as it would read with the chain off */
inline double rest_mv(uint32_t load_ppm, double vbat_mv, double chain_ma, double r_mohm)
{
    double sag_ma = battery_ma(load_ppm, vbat_mv, chain_ma) - CONFIG_LK_STANDBY_UA / 1000.0;
    return load_ppm == 0 ? vbat_mv : vbat_mv + r_mohm * sag_ma / 1000.0;
}

/* The resistance is learned from sag / modelled current. With a new chain current it has to change too, so that
 * the sag stays the same. load_ppm = typical duty of this discharge */
inline double rescale_r(double r_mohm, uint32_t load_ppm, double vbat_mv, double old_chain_ma, double new_chain_ma)
{
    double standby = CONFIG_LK_STANDBY_UA / 1000.0;
    return r_mohm * (battery_ma(load_ppm, vbat_mv, old_chain_ma) - standby) /
           (battery_ma(load_ppm, vbat_mv, new_chain_ma) - standby);
}

/* One discharge on battery, from unplugging USB to plugging it in again */
class ChainLearner {
public:
    static constexpr double k_calm_s = 20 * 60;         /* load unchanged for so long before a sample counts */
    static constexpr int k_samples = 10;                /* samples before the average counts */
    static constexpr double k_soc_max = 970;            /* above, the curve ends: no starting point */
    static constexpr double k_min_permille = 200;       /* first result after this much discharge ... */
    static constexpr double k_step_permille = 50;       /* ... then a better one every so often */
    static constexpr double k_weight_max = 500;         /* older discharges count at most like 50 % of the capacity */
    static constexpr double k_other_permille = 300, k_other_ratio = 1.5; /* another strip was connected */
    static constexpr double k_chain_min_ma = 10, k_chain_max_ma = 4000;

    /* chain_ma, weight: result of the earlier discharges (weight 0 = only the configured default) */
    void start(double now_s, uint32_t load_ppm, double vbat_mv, double chain_ma, double weight)
    {
        *this = ChainLearner();
        m_running = true;
        m_last_s = m_calm_s = now_s;
        m_load = load_ppm;
        m_vbat = vbat_mv;
        m_chain0 = m_chain = chain_ma;
        m_weight0 = m_weight = weight;
    }
    void stop() { m_running = false; }
    bool running() const { return m_running; }

    /* Adds the time since the last call at the duty that was set during it. Call it at every load change
     * (with the new duty) and before every sample. */
    void account(double now_s, uint32_t load_ppm)
    {
        if (!m_running) {
            return;
        }
        double h = (now_s - m_last_s) / 3600;
        m_last_s = now_s;
        if (m_load) {
            m_sum.lit_h += h;
            m_sum.duty_h += h * m_load;
            m_sum.x += h * chain_factor(m_load, m_vbat);
        } else {
            m_sum.off_h += h;
        }
        if (load_ppm != m_load) {
            m_load = load_ppm;
            m_calm_s = now_s;
            m_n = 0;
        }
    }

    /* New Vbat, after account(). True: chain_ma() and weight() have a new result.
     * chain_ma, r_mohm: values in use, for the sag correction */
    bool sample(double now_s, double vbat_mv, double chain_ma, double r_mohm)
    {
        if (!m_running) {
            return false;
        }
        m_vbat = vbat_mv;
        if (now_s - m_calm_s < k_calm_s) {
            return false;
        }
        /* Voltage and sums get the same average, so they stay a pair */
        Point p = m_sum;
        p.vbat = vbat_mv;
        p.load = m_load;
        if (m_n == 0) {
            m_avg = p;
        } else {
            m_avg.approach(p, 1.0 / 8);
        }
        if (++m_n < k_samples) {
            return false;
        }
        m_n = k_samples;
        Point &s = m_start[m_load != 0];
        double soc = soc_permille(rest_mv(m_avg.load, m_avg.vbat, chain_ma, r_mohm));
        if (!s.valid) {
            if (soc <= k_soc_max) {
                s = m_avg;
                s.valid = true;
            }
            return false;
        }
        double d = soc_permille(rest_mv(s.load, s.vbat, chain_ma, r_mohm)) - soc;
        if (d < m_next) {
            return false;
        }
        double lit_h = m_avg.lit_h - s.lit_h, off_h = m_avg.off_h - s.off_h, x = m_avg.x - s.x;
        double base = (CONFIG_LK_MCU_ON_UA * lit_h + CONFIG_LK_STANDBY_UA * off_h) / 1000;
        double chain_mah = CONFIG_LK_BATTERY_CAPACITY_MAH * d / 1000 - base;
        /* Not enough of the discharge comes from the chain: 3 % error of the charge level, 1 mA too little assumed
         * in standby, 15 % error of the base current must not matter much; and dimmed to a few percent the base
         * current is nearly everything, the rest would be a guess for higher brightness. Wait for more. */
        double err = 0.03 * CONFIG_LK_BATTERY_CAPACITY_MAH + 1.0 * off_h + 0.15 * CONFIG_LK_MCU_ON_UA / 1000 * lit_h;
        if (x <= 0 || err > 0.35 * chain_mah || chain_mah < 0.8 * base) {
            return false;
        }
        m_next = d + k_step_permille;
        double ma = chain_mah / x;
        if (ma < k_chain_min_ma || ma > k_chain_max_ma) {
            return false;
        }
        m_result = ma;
        m_result_permille = d;
        /* Far off the earlier discharges: another strip, forget them */
        bool other = d >= k_other_permille && (ma > m_chain0 * k_other_ratio || ma * k_other_ratio < m_chain0);
        double w0 = other ? 0 : m_weight0;
        m_chain = (m_chain0 * w0 + ma * d) / (w0 + d);
        m_weight = w0 + d > k_weight_max ? k_weight_max : w0 + d;
        return true;
    }

    double chain_ma() const { return m_chain; }              /* including the earlier discharges */
    double weight() const { return m_weight; }
    double result_ma() const { return m_result; }            /* this discharge alone ... */
    double result_permille() const { return m_result_permille; } /* ... over so much of the capacity */
    uint32_t mean_lit_ppm() const { return m_sum.lit_h > 0 ? (uint32_t)(m_sum.duty_h / m_sum.lit_h) : 0; }

private:
    struct Point {
        double vbat = 0, lit_h = 0, off_h = 0, x = 0, duty_h = 0;
        uint32_t load = 0;
        bool valid = false;
        void approach(const Point &p, double a)
        {
            vbat += (p.vbat - vbat) * a;
            lit_h += (p.lit_h - lit_h) * a;
            off_h += (p.off_h - off_h) * a;
            x += (p.x - x) * a;
        }
    };
    bool m_running = false;
    double m_last_s = 0, m_calm_s = 0, m_vbat = 3700;
    uint32_t m_load = 0;
    Point m_sum, m_avg, m_start[2]; /* since the start; averaged; starting points dark and lit */
    int m_n = 0;
    double m_next = k_min_permille;
    double m_chain0 = 0, m_weight0 = 0, m_chain = 0, m_weight = 0, m_result = 0, m_result_permille = 0;
};

} // namespace battery_model
