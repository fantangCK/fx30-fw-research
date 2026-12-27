#pragma once
/* FX30 6.01 libmpr: redirect the format loop to its native error event.
 * Caller holds playback lock. Never adopt a branch left by another owner. */
#include <stdint.h>
#include <string.h>
#define PB57_SITE 0xffa8cu
#define PB57_END 0xffc34u
#define PB57_STOCK 0xd37cec23u
#define PB57_STOP (0x14000000u | ((PB57_END-PB57_SITE)/4u))
struct guard57 { uintptr_t owner; int fault; };
static int guard57_change(struct guard57 *g, uintptr_t base, int enable,
                          int (*store)(uintptr_t,uint32_t))
{
    static const uint32_t entry[]={0xa9ba7bfd,0x52800301,0x910003fd,0xa9025bf5};
    static const uint32_t error[]={0x52800060,0x390137bf,0x39013bbf,0x390133a0};
    if (!base || g->fault || (g->owner && g->owner!=base) ||
        memcmp((void *)(base+0xffa00),entry,sizeof entry) ||
        memcmp((void *)(base+PB57_END),error,sizeof error)) return -1;
    uintptr_t site=base+PB57_SITE;
    volatile const uint32_t *live=(const volatile uint32_t *)site;
    uint32_t before=g->owner ? PB57_STOP : PB57_STOCK;
    uint32_t after=enable ? PB57_STOP : PB57_STOCK;
    if (*live!=before) return -1;
    if (before==after) return enable;
    if (store(site,after) || *live!=after) {
        if (*live==after) (void)store(site,before);
        if (*live!=before) g->fault=1;
        return -1;
    }
    g->owner=enable ? base : 0;
    return enable;
}
