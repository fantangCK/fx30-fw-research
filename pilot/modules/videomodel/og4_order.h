/* FX30 6.01 4K only. Keep the generated design immutable. Issue #29. */
#pragma once
#include <string.h>
static int og_order_copy(struct vm_patch *dst, const struct vm_patch *src, size_t n)
{
    static const uint32_t stock[] = {0,0x473,0x476,0x479};
    static const uint32_t old[] = {0x486,0x474,0x477,0x47a};
    static const uint32_t lab[] = {0x477,0x486,0x474,0x47a};
    size_t at=n;
    for (size_t i=0;i<n;i++) if (src[i].addr==0x3926e8) {
        if (at!=n) return 0;
        at=i;
    }
    if (at==n || src[at].len!=16 ||
        memcmp(src[at].stock,stock,16) || memcmp(src[at].patch,old,16)) return 0;
    memmove(dst,src,n*sizeof *src);
    dst[at].patch=(const uint8_t *)lab;
    return 1;
}
static int og4_order(struct vm_patch *dst, const struct vm_patch *src)
{
    return og_order_copy(dst,src,sizeof OG_AVCAM/sizeof *src);
}
