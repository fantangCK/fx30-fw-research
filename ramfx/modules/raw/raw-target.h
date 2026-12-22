#ifndef RAMFX_RAW_TARGET_H
#define RAMFX_RAW_TARGET_H
#include "../features.h"
/* Readback policy only. No cached request, CP writes or capture verification. */
static inline const char *ramfx_raw_target(uintptr_t base)
{
    if (!ramfx_raw_available(base) || !ramfx_burst_selected(base, 4))
        return "Stock";
    if (ramfx_raw_selected(base, 0) || ramfx_raw_selected(base, 1))
        return "A000";
    return "Stock";
}
#endif
