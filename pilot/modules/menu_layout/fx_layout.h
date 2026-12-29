#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Slots are display identities, never manifest indexes or loader instructions. */
static const char *const fx_layout_modules[]={
    "pilot_videomodel.so","pilot_looks.so","pilot_playback.so","pilot_fan.so",
    "pilot_sdb.so","pilot_checks.so","pilot_raw.so","pilot_burst.so",
    "pilot_cardspeed.so","pilot_canvas.so","pilot_monitor.so","pilot_grid.so",
    "pilot_sigma_ui.so","pilot_precapture.so","pilot_usbssd.so","pilot_menu_ui.so",
    "pilot_fwverify.so","pilot_menu_layout.so"
};
enum { FX_LAYOUT_GROUPS=9, FX_LAYOUT_MODULES=sizeof fx_layout_modules/sizeof *fx_layout_modules };
enum { FX_GRID_MAIN=FX_LAYOUT_GROUPS, FX_GRID_FRAMING, FX_GRID_STYLE, FX_GRID_PRESETS,
       FX_LAYOUT_PAGES, FX_LAYOUT_ITEMS=16 };
/* Reserved rank outside 1..16; no change to the exported struct size. */
enum { FX_LAYOUT_HIDDEN=UINT8_MAX };
typedef struct {
    /* 1-based priorities. Zero means append in the existing stable order. */
    uint8_t groups[FX_LAYOUT_GROUPS], modules[FX_LAYOUT_MODULES];
    uint8_t rows[FX_LAYOUT_GROUPS][FX_LAYOUT_MODULES];
    uint8_t compact;
    /* v1 prefix ends here. Stable source rows, never picker values. */
    uint8_t items[FX_LAYOUT_PAGES][FX_LAYOUT_ITEMS];
} FxLayout;
typedef int (*FxLayoutRead)(FxLayout *,size_t);
static inline unsigned fx_module_id(const char *name) {
    unsigned i=0;
    while(i<FX_LAYOUT_MODULES && (!name || strcmp(name,fx_layout_modules[i]))) ++i;
    return i;
}
