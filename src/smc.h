// Minimal access to the fans of the supported Macs (see models[] in smc.c). There is deliberately no generic "write any key" call.
#ifndef SMC_H
#define SMC_H
#include <stdbool.h>
#define MAX_FANS 2
typedef struct {
    int count;
    float min, max;                            // limits that every fan accepts
    float rpm[MAX_FANS], target[MAX_FANS];
    int mode[MAX_FANS];                        // 0 = macOS, 1 = manual
} FanInfo;
bool smc_open(void);
bool smc_read_fan(FanInfo *out);
bool smc_read_temps(float *avg, float *hot);   // hottest CPU core: average and peak sensor, in C
bool smc_set_auto(void);                       // every fan; needs root
bool smc_set_rpm(float rpm);                   // every fan; needs root; clamped to the fans' own limits
#endif
