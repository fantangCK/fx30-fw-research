#include "features.h"
#include <stddef.h>

extern int ramfx_og_apply(int enabled);

const char *ramfx_og_select(int enable)
{
    int os = ramfx_os_state();
    if (enable && os != 0)
        return os < 0 ? "Cold boot required" : "Restore HD OS first";
    switch (ramfx_og_apply(enable)) {
    case 0: return NULL;
    case -71: return "Exit S&Q first";
    case -72: return "Turn proxy off first";
    case -79: return "Unsupported region";
    default: return "OG settings unavailable";
    }
}
