#pragma once
#include <stdint.h>

struct Probe {
    double base_ma, chain_ma, r_mohm;
    bool learned;
};
Probe probe();
/* The percentage the firmware would show for this loaded voltage */
int probe_percent(uint32_t load_ppm, double vbat_mv);
