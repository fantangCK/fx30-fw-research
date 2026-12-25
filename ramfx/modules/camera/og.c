#include "../features.h"
#include <stddef.h>

extern const char *ramfx_og4_failure(void);
extern const char *ramfx_og_hs_issue(void);
extern int ramfx_og_apply(int enabled);
extern int ramfx_og_apply57(int enabled);
static int ramfx_og_apply_dispatch(int enable);

const char *ramfx_og_select(int enable)
{
    int os = ramfx_os_state();
    if (enable && os != 0)
        return os < 0 ? "Cold boot required" : "Restore HD OS first";
    switch (ramfx_og_apply_dispatch(enable)) {
    case 1: return "OG ready: switch to Movie";
    case -83: return "Switch to Still first";
    case -82: return "Restore HD OS first";
    case 0: return NULL;
    case -71: return "Exit S&Q";
    case -74: return "Check Frame Rate";
    case -75: return "OG: 4K 100/150/200M";
    case -76: return "OG: HS 23.98/50p";
    case -78: return ramfx_og_hs_issue() ? ramfx_og_hs_issue() : "OG: HS needs 420M";
    case -79: return "Check Region";
    case -80: return ramfx_og4_failure();
    case -85: return "OG guard unavailable";
    case -86: return "OG guard restore failed";
    case -87: return "OG: no libmpr";
    case -88: return "OG: pb table mismatch";
    case -89: return "OG: pb table io";
    case -81: return "OG: stock recovery";
    default: return "OG settings unavailable";
    }
}


static int apply_mode = -1;
static int ramfx_og_apply_dispatch(int enable)
{
    return apply_mode == RAMFX_OG_57K ? ramfx_og_apply57(enable) : ramfx_og_apply(enable);
}
const char *ramfx_og_select_profile(uintptr_t base,unsigned mode){
    if(!base || (mode!=RAMFX_OG_STOCK && mode!=RAMFX_OG_S4K && mode!=RAMFX_OG_57K))
        return "Unsupported OG profile";
    apply_mode = mode;
    const char *rc = ramfx_og_select(mode!=RAMFX_OG_STOCK);
    apply_mode = -1;
    return rc;
}
const char *ramfx_og_select_current(uintptr_t base){
    return ramfx_og_select_profile(base,RAMFX_OG_S4K);
}
extern int ramfx_og57_selected(void);
const char *ramfx_og_current_label(uintptr_t base){
    (void)base;
    return ramfx_og57_selected() ? "5.7K OG" : "4K OG";
}
