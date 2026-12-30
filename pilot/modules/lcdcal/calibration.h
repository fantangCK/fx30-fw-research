// SPDX-FileCopyrightText: 2026 Himpq and Pilot contributors (https://github.com/Himpq/Pilot)
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <math.h>
#include "calibration_data.h"
#include <string.h>

enum { TEMP, TINT, SAT, CONTRAST, GAMMA, RED, GREEN, BLUE, PARAMS };

static inline void color_mix(const int p[PARAMS], double mix[9])
{
    const double y[] = {.299, .587, .114};
    double gain[] = {1 + .020*p[TEMP] + .01*p[TINT],
                     1 - .020*p[TINT], 1 - .020*p[TEMP] + .01*p[TINT]};
    double norm = gain[0]*y[0] + gain[1]*y[1] + gain[2]*y[2];
    double sat = 1 + .05*p[SAT];
    for (int r = 0; r < 3; r++) {
        gain[r] *= (1 + .020*p[RED+r]) / norm;
        for (int k = 0; k < 3; ++k)
            mix[3*k+r] = gain[r] * ((k == r ? sat : 0) + (1-sat)*y[k]);
    }
}

static inline double tone_value(double normalized, double exponent, int contrast)
{
    double x = pow(normalized, exponent);
    return x + .12*contrast*(x-.5)*x*(1-x);
}
