/* FX30 6.01. Only the PAL HS50 / Proxy Off route owns the reordered table. */
#pragma once
#include "../../features.h"
#if RAMFX_OG4_ORDER_LAB && RAMFX_OG4_HS422_LAB
#error Select either global order or the scoped HS50 route, not both
#endif
struct og50_sample {
    struct ramfx_record_state rec;
    unsigned proxy, proxy_cell, quality;
};
static inline int og50_quality_ok(unsigned q)
{
    return q==8 || q==12 || q==16 || q==21 || q==26;
}
/* 0 = existing route, 1 = ordered PAL HS50, -1 = refuse before any change. */
static inline int og50_route(uintptr_t base, int (*read)(uintptr_t,struct og50_sample *))
{
    struct og50_sample a={0}, b={0};
    if (!read(base,&a) || !read(base,&b) || a.rec.format!=b.rec.format ||
        a.rec.region!=b.rec.region || a.rec.rate!=b.rec.rate) return -1;
    if (a.rec.format!=6 || a.rec.rate!=1) return 0;
    return a.rec.region==1 && a.proxy==1 && b.proxy==1 && a.proxy_cell==1 &&
        b.proxy_cell==1 && a.quality==b.quality && og50_quality_ok(a.quality) ? 1 : -1;
}
int ramfx_og50_sample(uintptr_t base, struct og50_sample *out);
int ramfx_og50_ordered(void);
int ramfx_og50_live(void);
int ramfx_og50_guard_intact(uintptr_t base);
int ramfx_og50_ready(void);
int ramfx_og50_fault(void);
void ramfx_og50_clear_fault(void);
int ramfx_og50_change(uintptr_t base,unsigned target);
int ramfx_og50_recover_order(void);
int ramfx_og4_guard_matches(uintptr_t base, unsigned parent, uintptr_t stock, uintptr_t current);
