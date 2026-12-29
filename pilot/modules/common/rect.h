#pragma once
#include <stdint.h>
typedef struct { uint32_t x,y,w,h; } Rect;
/* Fit inside the active image, not the LCD. Odd spare pixels go right/bottom. */
static inline int fit_rect(Rect a, uint32_t aw, uint32_t ah, Rect *out) {
    if (!out || !aw || !ah || !a.w || !a.h || a.x>UINT32_MAX-a.w || a.y>UINT32_MAX-a.h) return 0;
    uint32_t w=a.w,h=a.h;
    if ((uint64_t)w*ah > (uint64_t)h*aw) w=(uint64_t)h*aw/ah;
    else h=(uint64_t)w*ah/aw;
    if (!w || !h) return 0;
    *out=(Rect){a.x+(a.w-w)/2,a.y+(a.h-h)/2,w,h};
    return 1;
}
