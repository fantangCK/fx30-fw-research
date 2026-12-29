#include "../features.h"
#include <stdio.h>

/* FX30 6.01 appFw: descriptor 0x432a8a8, setting 0x603, event 0x1c5b.
 * The menu setter takes a row ID, not the model value or string ID. */
static unsigned original = 4;

unsigned ramfx_fan_get(uintptr_t base)
{
    if (!base) return 4;
    const uintptr_t *ops = (const uintptr_t *)(base + 0x432a900);
    if (ops[0] != base + 0x1dfdf6c || ops[2] != base + 0x1e4f048)
        return 4;
    return ((unsigned (*)(void))ops[0])();
}

static unsigned apply(uintptr_t base, unsigned value)
{
    ((void (*)(unsigned))(base + 0x1e4f048))(0x9fd + value);
    return ramfx_fan_get(base);
}

const char *ramfx_fan_select(uintptr_t base, unsigned value)
{
#ifdef RAMFX_DIAGNOSTICS
    if (ramfx_still_fan_pending()) return "Stop fan first";
#endif
    unsigned before = ramfx_fan_get(base);
    if (before > 3 || value > 3) return "Fan unavailable";
    if (before == value) return NULL;
    if (original > 3) original = before;
    unsigned after = apply(base, value);
    fprintf(stderr,"FX30_RAMFX_FAN before=%u requested=%u after=%u\n",before,value,after);
    if (after == value) return NULL;
    if (after != before && apply(base, before) != before) return "Fan restore failed";
    return "Fan change rejected";
}

const char *ramfx_fan_restore(uintptr_t base)
{
#ifdef RAMFX_DIAGNOSTICS
    int level;
    const char *error = ramfx_still_fan(base, STILL_RESET, &level);
    if (error) return error;
#endif
    if (original > 3) return NULL;
    const char *reason = ramfx_fan_select(base, original);
    if (!reason) original = 4;
    return reason;
}
