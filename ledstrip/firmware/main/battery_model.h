#pragma once
/*
 * Current model of the board and learning of the chain current from the discharge.
 * Pure calculation without ESP-IDF; sim/ runs it together with battery.cpp and light_driver.cpp on a computer.
 *
 * The board cannot measure current. What it sees is how fast the charge level falls:
 *
 *   capacity x (charge level at the start - now) = base current x time + chain current x X
 *   X = sum of PWM duty x 4.5 V / (Vbat x efficiency) x time
 *
 * X is added up with the duty that was really set (dimming, LK_MAX_DUTY_PCT, weak-battery cap), piece by piece
 * between the load changes. Unknown are the chain current at 100 % duty and, less so, the base current.
 *
 * One discharge gives one equation for both. Dimmed to a few percent, for example, nearly everything is base
 * current and the discharge says little about the chain. So the two values are kept with their uncertainties
 * (Estimate, a Kalman filter with two states): each discharge changes the value it says most about.
 */
#include <math.h>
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

/* What the board draws from the battery */
struct Model {
    double base_ma = CONFIG_LK_MCU_ON_UA / 1000.0;   /* chain lit: microcontroller, radio, boost converter */
    double chain_ma = CONFIG_LK_CHAIN_CURRENT_MA;    /* chain at 100 % duty on 4.5 V */
    static constexpr double k_standby_ma = CONFIG_LK_STANDBY_UA / 1000.0;

    /* Average battery current. load_ppm = PWM duty (1000000 = always on, 0 = chain off) */
    double battery_ma(uint32_t load_ppm, double vbat_mv) const
    {
        return load_ppm == 0 ? k_standby_ma : base_ma + chain_ma * chain_factor(load_ppm, vbat_mv);
    }
    /* Vbat as it would read with the chain off */
    double rest_mv(uint32_t load_ppm, double vbat_mv, double r_mohm) const
    {
        return vbat_mv + r_mohm * (battery_ma(load_ppm, vbat_mv) - k_standby_ma) / 1000;
    }
};

/* Voltage drop at switch-on: Vbat before minus Vbat at the duty load_ppm. The battery path resistance (cell, holder,
 * Q3, trace) follows from it and the model. The drop is kept instead of the resistance, because it stays true when
 * the model is learned or a constant is changed. */
struct Sag {
    double drop_mv = 0; /* 0 = not measured yet */
    uint32_t load_ppm = 0;
    double vbat_mv = 0;

    double ma(const Model &m) const { return m.battery_ma(load_ppm, vbat_mv) - Model::k_standby_ma; }
    double r_mohm(const Model &m) const { return drop_mv * 1000 / ma(m); }
    void set_r(double r_mohm, const Model &m) { drop_mv = r_mohm * ma(m) / 1000; }
};

/* The model and how sure it is: variances of the base and chain current and their covariance, in mA^2 */
struct Estimate {
    static constexpr double k_base_min_ma = 0.3, k_base_max_ma = 50, k_chain_min_ma = 10, k_chain_max_ma = 4000;
    static constexpr double k_var_base = 2 * 2;       /* how sure the configured base current is */
    static constexpr double k_var_base_max = 10 * 10; /* and when the discharges contradict it */

    Model m;
    double var_base = k_var_base, cov = 0, var_chain = 200 * 200;
    bool learned = false; /* false: only the configured values */

    double chain_err_ma() const { return sqrt(var_chain); }

    /* Between two discharges: the cell ages, and all discharges share the errors of the voltage curve */
    void loosen()
    {
        if (var_base < k_var_base) {
            var_base = var_base + 2 < k_var_base ? var_base + 2 : k_var_base;
        }
        if (learned) {
            var_chain += 0.05 * 0.05 * m.chain_ma * m.chain_ma;
        }
    }

    /* A discharge: mah = lit_h x base current + x x chain current, +- err_mah */
    struct Discharge {
        double mah = 0, err_mah = 0, lit_h = 0, x = 0;
    };

    /* The discharge does not fit the values so far (2 sigma; 1 sigma while the chain current is little more than a
     * guess, because its uncertainty is one, too) */
    bool misfit(const Discharge &d) const
    {
        double off = d.mah - (d.lit_h * m.base_ma + d.x * m.chain_ma);
        return off * off > (known(0.5) ? 4 : 1) * variance(d);
    }

    /* True: the earlier discharges had another strip */
    bool update(const Discharge &d)
    {
        const double lit_h = d.lit_h, x = d.x;
        double off = d.mah - (lit_h * m.base_ma + x * m.chain_ma), var = variance(d);
        bool wrong = misfit(d), was_known = known(0.35);
        if (wrong && off * off > var) {
            /* The values were less sure than they seemed: first both in the same proportion, so that a long dimmed
             * discharge mainly corrects the base current and a bright one the chain current. The base current is
             * roughly known, the rest is the chain (another strip). */
            double err2 = d.err_mah * d.err_mah;
            double k = (off * off - err2) / (var - err2), k_max = k_var_base_max / var_base;
            k = k < k_max ? k : k_max > 1 ? k_max : 1;
            var_base *= k;
            cov *= k;
            var_chain *= k;
            var = variance(d);
            if (off * off > var) {
                var_chain += (off * off - var) / (x * x);
                var = off * off;
            }
        }
        double pb = var_base * lit_h + cov * x, pc = cov * lit_h + var_chain * x;
        double old = m.chain_ma, base = m.base_ma + pb / var * off;
        m.chain_ma += pc / var * off;
        var_base -= pb * pb / var;
        cov -= pb * pc / var;
        var_chain -= pc * pc / var;
        var_base = var_base > 0.01 ? var_base : 0.01; /* rounding */
        var_chain = var_chain > 1 ? var_chain : 1;
        m.base_ma = limit(base, k_base_min_ma, k_base_max_ma);
        m.chain_ma += cov / var_base * (m.base_ma - base); /* what the base current cannot be is the chain's */
        m.chain_ma = limit(m.chain_ma, k_chain_min_ma, k_chain_max_ma);
        bool other = was_known && wrong && (m.chain_ma > old * 1.5 || m.chain_ma * 1.5 < old);
        learned = true;
        return other;
    }

private:
    bool known(double rel_err) const { return learned && chain_err_ma() < rel_err * m.chain_ma; }
    double variance(const Discharge &d) const
    {
        return var_base * d.lit_h * d.lit_h + 2 * cov * d.lit_h * d.x + var_chain * d.x * d.x + d.err_mah * d.err_mah;
    }
    static double limit(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
};

/* One discharge on battery, from unplugging USB to plugging it in again */
class ChainLearner {
public:
    static constexpr double k_calm_s = 20 * 60;       /* load unchanged for so long before a sample counts */
    static constexpr int k_samples = 10;              /* samples before the average counts */
    static constexpr double k_soc_max = 970;          /* above, the curve ends: only a rough starting point */
    static constexpr double k_useful = 10;            /* a result counts if its error is at most so many times that of
                                                       * the present value, or if it shows that this value is wrong */
    static constexpr double k_better = 0.85;          /* next result when its error is so much smaller */

    /* before: result of the earlier discharges */
    void start(double now_s, uint32_t load_ppm, double vbat_mv, const Estimate &before)
    {
        *this = ChainLearner();
        m_running = true;
        m_last_s = m_calm_s = now_s;
        m_load = load_ppm;
        m_vbat = vbat_mv;
        m_before = before;
        m_before.loosen();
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

    /* New Vbat, after account(). True: estimate() has a new result.
     * model, r_mohm: values in use, for the sag correction */
    bool sample(double now_s, double vbat_mv, const Model &model, double r_mohm)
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
        /* Compare with the first calm phase of every brightness and take the comparison with the smallest error */
        Result best;
        for (const Point &s : m_start) {
            Result r = compare(s, model, r_mohm);
            if (r.err_ma > 0 && (best.err_ma <= 0 || r.err_ma < best.err_ma)) {
                best = r;
            }
        }
        /* A cell that is charged every day may never leave the end of the curve: start there as well, but replace
         * that point by the first good one. */
        Point &own = m_start[band(m_load)];
        if (!own.valid || own.rough) {
            bool rough = soc_permille(model.rest_mv(m_avg.load, m_avg.vbat, r_mohm)) > k_soc_max;
            if (!own.valid || !rough) {
                own = m_avg;
                own.valid = true;
                own.rough = rough;
            }
        }
        if (best.err_ma <= 0 || (m_result.err_ma > 0 && best.err_ma > k_better * m_result.err_ma) ||
            (best.err_ma > k_useful * m_before.chain_err_ma() && !m_before.misfit(best.d))) {
            return false;
        }
        /* The better result replaces the last one of this discharge: always calculated from the state before it */
        m_result = best;
        m_estimate = m_before;
        m_other = m_estimate.update(best.d);
        return true;
    }

    const Estimate &estimate() const { return m_estimate; }      /* including the earlier discharges */
    bool other_strip() const { return m_other; }                 /* the earlier discharges had another strip */
    double result_permille() const { return m_result.permille; } /* used in this discharge */

private:
    struct Point {
        double vbat = 0, lit_h = 0, off_h = 0, x = 0;
        uint32_t load = 0;
        bool valid = false, rough = false;
        void approach(const Point &p, double a)
        {
            vbat += (p.vbat - vbat) * a;
            lit_h += (p.lit_h - lit_h) * a;
            off_h += (p.off_h - off_h) * a;
            x += (p.x - x) * a;
        }
    };
    struct Result {
        Estimate::Discharge d;
        double permille = 0;
        double err_ma = 0; /* what d.err_mah means for the chain current; 0 = no result */
    };

    /* One starting point per brightness (steps of a factor of 2), 0 = off */
    static constexpr int k_bands = 9;
    static int band(uint32_t load_ppm)
    {
        int b = 0;
        for (uint32_t limit = 0; b < k_bands - 1 && load_ppm > limit; b++) {
            limit = limit ? limit * 2 : 8000;
        }
        return b;
    }

    /* The discharge between the starting point s and now */
    Result compare(const Point &s, const Model &model, double r_mohm) const
    {
        Result r;
        if (!s.valid) {
            return r;
        }
        const double cap = CONFIG_LK_BATTERY_CAPACITY_MAH;
        double v = model.rest_mv(m_avg.load, m_avg.vbat, r_mohm);
        double start = soc_permille(model.rest_mv(s.load, s.vbat, r_mohm)), d = start - soc_permille(v);
        double off_h = m_avg.off_h - s.off_h;
        r.d.lit_h = m_avg.lit_h - s.lit_h;
        r.d.x = m_avg.x - s.x;
        r.d.mah = cap * d / 1000 - Model::k_standby_ma * off_h;
        r.permille = d;
        if (r.d.x <= 0) {
            return r;
        }
        /* Part of the sag builds up over an hour. It is not in r_mohm and only cancels out if the current is the same
         * at both points; under a high current it may not be complete at the first one. */
        Model seen = model;
        double chain = (r.d.mah - model.base_ma * r.d.lit_h) / r.d.x;
        if (chain > seen.chain_ma) {
            seen.chain_ma = chain;
        }
        double i1 = seen.battery_ma(s.load, s.vbat), i2 = seen.battery_ma(m_avg.load, m_avg.vbat);
        double slow_mv = 0.10 * fabs(i1 - i2) + 0.03 * i1;
        double per_mv = (soc_permille(v + 25) - soc_permille(v - 25)) / 50;
        /* Error: charge level 2 % of the capacity and 10 % of the difference, slow sag, end of the curve, 1 mA more
         * in standby */
        double end = s.rough && start > k_soc_max ? start - k_soc_max : 0;
        r.d.err_mah = cap * (20 + 0.1 * fabs(d) + per_mv * slow_mv + end) / 1000 + 1.0 * off_h;
        r.err_ma = r.d.err_mah / r.d.x;
        return r;
    }

    bool m_running = false, m_other = false;
    double m_last_s = 0, m_calm_s = 0, m_vbat = 3700;
    uint32_t m_load = 0;
    Point m_sum, m_avg, m_start[k_bands]; /* since the start; averaged; starting points */
    int m_n = 0;
    Result m_result; /* best of this discharge */
    Estimate m_before, m_estimate;
};

} // namespace battery_model
