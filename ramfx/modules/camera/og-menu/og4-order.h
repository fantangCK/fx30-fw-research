/* FX30 6.01, experimental 4K av-cam order (ArcaneLantern issue #29).
 * Only transform the unpacked design, never a live or foreign image. */
#pragma once
#include <stdint.h>
#include <string.h>
static int og4_order(unsigned char *ap, size_t size)
{
    static const uint32_t stock[] = {0,0x473,0x476,0x479};
    static const uint32_t old[] = {0x486,0x474,0x477,0x47a};
    static const uint32_t lab[] = {0x477,0x486,0x474,0x47a};
    unsigned char *target = NULL;
    while (size) {
        if (size < 6 || !ap[4] || ap[5] > 1) return 0;
        size_t span = 6u + ap[4]*(1u+ap[5]);
        if (span > size) return 0;
        if (!memcmp(ap,"\xe8\x26\x39\x00",4)) {
            if (target || ap[4]!=16 || ap[5]!=1 ||
                memcmp(ap+6,stock,16) || memcmp(ap+22,old,16)) return 0;
            target = ap+22;
        }
        ap += span;
        size -= span;
    }
    if (!target) return 0;
    memcpy(target,lab,sizeof lab);
    return 1;
}
