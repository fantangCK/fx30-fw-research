/* FX30 6.01 4K only. Keep the generated design immutable. Issue #29. */
#pragma once
#include <string.h>
static int og4_order(struct vm_patch *dst, const struct vm_patch *src)
{
    static const uint32_t stock[] = {0,0x473,0x476,0x479};
    static const uint32_t old[] = {0x486,0x474,0x477,0x47a};
    static const uint32_t lab[] = {0x477,0x486,0x474,0x47a};
    if (src[0].addr!=0x3926e8 || src[0].len!=16 ||
        memcmp(src[0].stock,stock,16) || memcmp(src[0].patch,old,16)) return 0;
    for (size_t i=1;i<sizeof OG_AVCAM/sizeof *src;i++)
        if (src[i].addr==src[0].addr) return 0;
    memmove(dst,src,sizeof OG_AVCAM);
    dst[0].patch=(const uint8_t *)lab;
    return 1;
}
