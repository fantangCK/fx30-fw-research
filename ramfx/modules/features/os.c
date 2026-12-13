#include "features.h"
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
