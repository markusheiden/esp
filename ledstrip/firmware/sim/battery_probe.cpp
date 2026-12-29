/* The real battery.cpp, plus access to what it has learned */
#include "../main/battery.cpp"
#include "battery_probe.h"

Probe probe()
{
    return {s_estimate.m.base_ma, s_estimate.m.chain_ma, (double)s_r_mohm, s_estimate.learned};
}

int probe_percent(uint32_t load_ppm, double vbat_mv)
{
    return mv_to_percent((int)s_estimate.m.rest_mv(load_ppm, vbat_mv, s_r_mohm));
}
