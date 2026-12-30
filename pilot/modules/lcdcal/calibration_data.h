// SPDX-FileCopyrightText: 2026 Himpq and Pilot contributors (https://github.com/Himpq/Pilot)
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

typedef struct {
    uint16_t matrix[9], curve[3][49];
} Calibration;

// Q9 unity is loaded by CP 0xbb366e. The output functions mask to 11 bits.
// RGB order and column-major layout are provisional until measured on LCD.
static inline int coefficient(uint16_t raw)
{
    return ((raw & 2047) ^ 1024) - 1024;
}

static inline int valid_base(const Calibration *base)
{
    for (int i = 0; i < 9; i++) {
        int n = coefficient(base->matrix[i]);
        if (base->matrix[i] > 2047 && base->matrix[i] != (uint16_t)n) return 0;
        if (i % 4 == 0 && n < 128) return 0;
    }
    for (int c = 0; c < 3; c++) {
        const uint16_t *v = base->curve[c];
        if (v[0] > 512 || v[48] < 768 || v[48] > 2047) return 0;
        for (int i = 1; i < 49; i++) if (v[i] < v[i-1]) return 0;
    }
    return 1;
}

/* A source is the unmodified display profile for this brightness. Never
 * substitute an identity table or reuse a previously transformed output. */
static inline int lcd_source_valid(const Calibration *base)
{
    if(!base || !valid_base(base)) return 0;
    for(int c=0;c<3;c++) if(base->curve[c][0] || base->curve[c][48]!=1280) return 0;
    return 1;
}
