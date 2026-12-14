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
    case -71: return "Use ordinary Movie mode";
    case -72: return "Turn proxy off first";
    case -73: return "Set XAVC S 4K first";
    case -74: return "Set native 23.98p / 25p first";
    case -75: return "Select native OG Quality";
    case -79: return "Unsupported region";
    default: return "OG settings unavailable";
    }
}

int ramfx_og_mode(void)
{
    int hs=ramfx_hs_active();
    return hs<0 ? -1 : hs ? RAMFX_OG_HS_AP :
           ramfx_og_active() ? RAMFX_OG_S4K : RAMFX_OG_STOCK;
}

const char *ramfx_og_select_profile(uintptr_t base, unsigned mode)
{
    int current=ramfx_og_mode();
    if (mode>RAMFX_OG_HS_AP) return "Unsupported OG profile";
    if (mode==RAMFX_OG_STOCK && (current==RAMFX_OG_HS_AP || current<0))
        return ramfx_hs_select(base,0);
    if (mode==RAMFX_OG_HS_AP) {
        int os=ramfx_os_state();
        if (os) return os<0 ? "Cold boot required" : "Restore HD OS first";
        if (current!=RAMFX_OG_STOCK && current!=RAMFX_OG_HS_AP)
            return "Switch OG to Stock first";
        return ramfx_hs_select(base,1);
    }
    if (mode==RAMFX_OG_S4K && (current==RAMFX_OG_HS_AP || current<0))
        return "Switch OG to Stock first";
    return ramfx_og_select(mode==RAMFX_OG_S4K);
}

static unsigned native_format(uintptr_t base)
{
    typedef unsigned (*getter)(void);
    return base ? ((getter)(base+0x1de69f4u))() : ~0u;
}

const char *ramfx_og_select_current(uintptr_t base)
{
    switch(native_format(base)) {
    case 7: return ramfx_og_select_profile(base,RAMFX_OG_S4K);
#ifdef RAMFX_EXPERIMENTAL_HS_AP
    case 6: return ramfx_og_select_profile(base,RAMFX_OG_HS_AP);
#endif
    default: return "Unsupported native format";
    }
}

const char *ramfx_og_current_label(uintptr_t base)
{
    const int region=ramfx_og_region();
    switch(native_format(base)) {
    case 7: return region==1 ? "OG: S 4K 25p" :
                   region==0 ? "OG: S 4K 23.98p" : "OG: Unsupported region";
#ifdef RAMFX_EXPERIMENTAL_HS_AP
    case 6: return region==0 ? "HS 4K 23.98p [AP Test]" : "HS AP: NTSC only";
#endif
    default: return "OG: Unsupported format";
    }
}
