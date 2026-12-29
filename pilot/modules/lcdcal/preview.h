// SPDX-License-Identifier: GPL-3.0-only
// Shared by the desktop renderer and the FX30 Canvas reference chart.
#pragma once
#include "transform.h"
static inline uint8_t lcd_channel(const LcdTransform *t,const uint8_t *src,int c)
{
    int v=0;
    for(int k=0;k<3;k++) v+=t->mix[3*k+c]*src[k];
    if(v<0) v=0;
    if(v>255*16384) v=255*16384;
    int code=((int64_t)v*1280+255*8192)/(255*16384);
    return (uint8_t)((t->tone[code]*255+640)/1280);
}
