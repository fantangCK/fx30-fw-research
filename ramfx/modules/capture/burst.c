#include "../features.h"
#include "still-abi.h"
#include <stdio.h>
uint32_t ramfx_burst_available(uintptr_t base)
{
    return still_mode(base) && ((get_fn)(base + 0x1e231fc))() <= 1 &&
           ((get_fn)(base + 0x1e25684))() <= 3;
}

int ramfx_burst_selected(uintptr_t base, uint32_t value)
{
    if (!still_mode(base))
        return 0;
    uint32_t drive = ((get_fn)(base + 0x1e231fc))();
    uint32_t speed = ((get_fn)(base + 0x1e25684))();
    return value == 4 ? drive == 0 : drive == 1 && speed == value;
}

int ramfx_burst_select(uintptr_t base, uint32_t value)
{
    if (value > 4 || !still_mode(base))
        return 0;
    get_fn get_drive = (get_fn)(base + 0x1e231fc);
    get_fn get_speed = (get_fn)(base + 0x1e25684);
    set_fn set_drive = (set_fn)(base + 0x1e36a9c);
    set_fn set_speed = (set_fn)(base + 0x1e36b28);
    uint32_t old_drive = get_drive(), old_speed = get_speed();
    if (old_drive > 1 || old_speed > 3) {
        fprintf(stderr, "FX30_RAMFX_SET rejected=unsupported-drive-state drive=%u speed=%u\n",
                old_drive, old_speed);
        return 0;
    }
    uint32_t drive = value != 4;
    if (old_drive != drive)
        set_drive(drive);
    if (drive && get_drive() == drive && get_speed() != value)
        set_speed(value);
    uint32_t after_drive = get_drive(), after_speed = get_speed();
    fprintf(stderr, "FX30_RAMFX_SET BURST before=%u/%u requested=%u/%u after=%u/%u\n",
            old_drive, old_speed, drive, value, after_drive, after_speed);
    if (after_drive == drive && (!drive || after_speed == value))
        return 1;
    if (drive && after_speed != old_speed)
        set_speed(old_speed);
    if (after_drive != old_drive)
        set_drive(old_drive);
    fprintf(stderr, "FX30_RAMFX_SET BURST rollback=%u/%u\n", get_drive(), get_speed());
    return 0;
}

