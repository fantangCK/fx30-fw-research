#include "../features.h"
#include <stddef.h>

static int os_state; /* 0 stock, 1 read back active, -1 restart required */

int ramfx_os_state(void)
{
    return os_state;
}

#ifdef RAMFX_HD_OS
extern int ramfx_hd_os(int apply);
#endif

const char *ramfx_os_select(int enable)
{
#ifdef RAMFX_HD_OS
    if (os_state < 0)
        return "Cold boot required";
    if (ramfx_og_active())
        return "Restore OG first";
    int rc = ramfx_hd_os(enable);
    if (rc == 0) {
        os_state = enable;
        return NULL;
    }
    if (rc == -2) {
        os_state = -1;
        return "Cold boot required";
    }
    return "HD OS failed; see log";
#else
    (void)enable;
    return "HD OS unavailable";
#endif
}

const char *ramfx_os_select_current(uintptr_t base, int enable)
{
#ifndef RAMFX_HD_OS
    (void)base;
#else
    if (enable) {
        if (!base) return "HD OS unavailable";
        typedef unsigned (*getter)(void);
        typedef const unsigned *(*cell)(void);
        const unsigned *mode=((cell)(base+0x293c9e4u))();
        const unsigned *expo=((cell)(base+0x294e2c0u))();
        const unsigned *region=((cell)(base+0x293dc78u))();
        if (!mode || !expo || *mode!=1 || *expo==2) return "Use ordinary Movie mode";
        if (((getter)(base+0x1de69f4u))()!=8) return "Set XAVC S HD first";
        if (!region || *region>1 || ((getter)(base+0x1de736cu))()!=*region)
            return "Set native HD 59.94p / 50p";
    }
#endif
    return ramfx_os_select(enable);
}
