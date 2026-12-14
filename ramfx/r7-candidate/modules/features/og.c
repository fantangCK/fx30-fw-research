#include "features.h"
#include <stddef.h>

extern const char *ramfx_og4_failure(void);
extern int ramfx_og_apply(int enabled);

const char *ramfx_og_select(int enable)
{
    int os = ramfx_os_state();
    if (enable && os != 0)
        return os < 0 ? "Cold boot required" : "Restore HD OS first";
    switch (ramfx_og_apply(enable)) {
    case 1: return "Switch to Movie to check";
    case -83: return "Switch to Still first";
    case -82: return "Restore HD OS first";
    case 0: return NULL;
    case -71: return "Exit S&Q";
    case -72: return "Turn proxy off first";
    case -73: return "Set XAVC S/HS 4K first";
    case -74: return "Set native 25p/50p first";
    case -75: return "Select native OG Quality";
    case -79: return "PAL only";
    case -80: return ramfx_og4_failure();
    case -85: return "OG guard unavailable";
    case -86: return "OG guard restore failed";
    case -81: return "RECOVERY: Stock in Still";
    default: return "OG settings unavailable";
    }
}


const char *ramfx_og_select_profile(uintptr_t base,unsigned mode){
    if(!base || mode>RAMFX_OG_S4K)return "Unsupported OG profile";
    return ramfx_og_select(mode==RAMFX_OG_S4K);
}
const char *ramfx_og_select_current(uintptr_t base){
    return ramfx_og_select_profile(base,RAMFX_OG_S4K);
}
const char *ramfx_og_current_label(uintptr_t base){
    (void)base;
    return "4K OG 25/50p";
}
