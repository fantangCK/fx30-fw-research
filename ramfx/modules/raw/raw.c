#include "../features.h"
#include "../capture/still-abi.h"
#include <stdio.h>
/* FX30 6.01 File Format (0x386), separate from RAW File Type (0x387). */
uint32_t ramfx_still_format(uintptr_t base)
{
    return ((get_fn)(base + 0x1e31428))();
}

uint32_t ramfx_raw_available(uintptr_t base)
{
    return still_mode(base) && ((get_fn)(base + 0x1de42d0))();
}

int ramfx_raw_selected(uintptr_t base, uint32_t value)
{
    return ramfx_raw_available(base) && ((get_fn)(base + 0x1e312a0))() == value;
}

int ramfx_raw_select(uintptr_t base, uint32_t value)
{
    if ((value != 0 && value != 1 && value != 5) || !ramfx_raw_available(base)) {
        fprintf(stderr, "FX30_RAMFX_SET rejected=raw-slot-or-value\n");
        return 0;
    }
    get_fn get = (get_fn)(base + 0x1e312a0);
    set_fn set = (set_fn)(base + 0x1e48e90);
    uint32_t before = get();
    if (before != value)
        set(value);
    uint32_t after = get();
    fprintf(stderr, "FX30_RAMFX_SET RAW before=%u requested=%u after=%u\n",
            before, value, after);
    return after == value;
}

