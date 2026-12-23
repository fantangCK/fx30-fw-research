#ifndef RAMFX_RAW_TARGET_H
#define RAMFX_RAW_TARGET_H
#include "../features.h"
/* Readback policy only. No cached request, CP writes or capture verification. */
static inline unsigned ramfx_raw_adc_mode(uintptr_t base)
{
    /* 0x43f4c58 + n*0x98: RAW, RAW & JPEG, RAW & HEIF, JPEG, HEIF.
     * Unknown formats must never opt into A000. */
    if (ramfx_raw_available(base) && ramfx_burst_selected(base, 4) &&
        ramfx_still_format(base) <= 2 &&
        (ramfx_raw_selected(base, 0) || ramfx_raw_selected(base, 1)))
        return 4;
    return 3;
}
static inline const char *ramfx_raw_target(uintptr_t base)
{
    return ramfx_raw_adc_mode(base) == 4 ? "A000" : "Stock";
}
#endif
