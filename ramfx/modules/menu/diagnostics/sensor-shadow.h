#ifndef RAMFX_SENSOR_SHADOW_H
#define RAMFX_SENSOR_SHADOW_H
#include "sensor-selector.h"
int sensor_shadow(void *ctx, adc14_stable_reader read_line, unsigned char out[7]);
#endif
