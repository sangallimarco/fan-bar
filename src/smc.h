// Minimal access to the Mac mini (M1) fan. There is deliberately no generic "write any key" call.
#ifndef SMC_H
#define SMC_H
#include <stdbool.h>
typedef struct { float rpm, min, max, target; int mode; } FanInfo;  // mode: 0 = macOS, 1 = manual
bool smc_open(void);
bool smc_read_fan(FanInfo *out);
bool smc_read_temps(float *avg, float *hot);   // hottest CPU core: average and peak sensor, in C
bool smc_set_auto(void);                       // needs root
bool smc_set_rpm(float rpm);                   // needs root; clamped to the fan's own limits
#endif
