// SPDX-FileCopyrightText: 2026 Himpq and Pilot contributors (https://github.com/Himpq/Pilot)
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "display.h"
#include "calibration.h"

static int make_transform(const int p[PARAMS], LcdTransform *t)
{
    double mix[9];
    for (int i = 0; i < PARAMS; ++i) if (p[i] < -7 || p[i] > 7) return 0;
    color_mix(p, mix);
    for (int i = 0; i < 9; ++i) {
        int q = (int)round(mix[i]*16384);
        if (q < -32768 || q > 32767) return 0;
        t->mix[i] = q;
    }
    double exponent = exp2(-.05*p[GAMMA]);
    for (unsigned i = 0; i <= 1280; ++i)
        t->tone[i] = (uint16_t)round(1280*tone_value(i/1280., exponent, p[CONTRAST]));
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

static inline int lcd_transform_base(const Calibration *base,const LcdTransform *t,Calibration *out)
{
    if(!out || out==base || !t || !lcd_source_valid(base)) return 0;
    if(t->tone[0] || t->tone[1280]!=1280) return 0;
    for(int i=1;i<=1280;i++) if(t->tone[i]<t->tone[i-1]) return 0;
    Calibration next=*base;
    for(int c=0;c<3;c++) {
        for(int r=0;r<3;r++) {
            int acc=0,i=3*c+r;
            for(int k=0;k<3;k++) acc+=t->mix[3*k+r]*coefficient(base->matrix[3*c+k]);
            int v=(acc+8192-(acc<0))>>14;
            if(v < -1024 || v>1023) return 0;
            if(v!=coefficient(base->matrix[i])) next.matrix[i]=v&2047;
        }
        for(int i=0;i<49;i++) {
            unsigned v=base->curve[c][i];
            next.curve[c][i]=t->tone[v];
        }
    }
    if(!lcd_source_valid(&next)) return 0;
    *out=next;
    return 1;
}

static inline int lcd_convert(const Calibration *base,const int *p,Calibration *out)
{
    LcdTransform t;
    return p && make_transform(p,&t) && lcd_transform_base(base,&t,out);
}
