#include "./video-rates.h"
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
    return "HD OS Failed";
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
        if (!base) return "Restart Required";
        typedef unsigned (*getter)(void);
        typedef const unsigned *(*cell)(void);
        const unsigned *mode=((cell)(base+0x293c9e4u))();
        const unsigned *expo=((cell)(base+0x294e2c0u))();
        const unsigned *region=((cell)(base+0x293dc78u))();
        if (!mode || !expo) return "Mode Read Failed";
        if (*expo==2) return "Exit S&Q";
        /* The patch rewrites CP code paths via DMA; it must land before
         * Movie entry so the new drive-mode path is not already cached. */
        if (*mode!=0) return "Switch to Still";
        if (((getter)(base+0x1de69f4u))()!=8) return "Use XAVC-S-HD";
        if (!region || *region>1 || !ramfx_hd_os_rate_ok(*region, ((getter)(base+0x1de736cu))()))
            return "Check HD Rate";
    }
#endif
    return ramfx_os_select(enable);
}
