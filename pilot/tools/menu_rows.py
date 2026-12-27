"""Apply only to a disposable copy of the pinned FX30 menu source."""
from pathlib import Path
import sys
p=Path(sys.argv[1]); s=p.read_text()
def edit(a,b):
    global s
    if s.count(a)!=1: raise SystemExit('unexpected FX30 layout: '+a)
    s=s.replace(a,b)
# FX30 6.01: list runs from y=46 to the native footer at y=424.
a='    hide_layout_item(g_layout_293, 16u);'
edit(a,a+'''
    uint8_t *list = g_layout_293 + APPFW_LAYOUT_ITEM_SIZE;
    uint8_t *arrow = g_layout_293 + 18u * APPFW_LAYOUT_ITEM_SIZE;
    if (*(uint32_t *)(list+0x24) == 46 && *(uint32_t *)(list+0x2c) == 216 &&
        *(uint32_t *)(arrow+0x24) == 253) {
        *(uint32_t *)(list+0x2c) = 7u * 54u;
        *(uint32_t *)(arrow+0x24) = 410u;
    }
''')
a='static void pilot_293_view_update_hook(void *view, uint32_t flag)\n{'
edit(a,'''/* Scope the native page divisor and widget row count
 * to one Pilot draw. Never leave a permanent change to Sony lists. */
static void pilot_draw_list(void *view, uint32_t flag)
{
    static int failed;
    const uint32_t four = 0x52800081u, seven = 0x528000e1u;
    const uintptr_t divisor = g_appfw_base + 0x259c5b0u;
    const uintptr_t rows = g_appfw_base + 0x259c958u;
    if (failed || !g_api || !g_api->memory_patch || !view || view != g_active_293_view || !g_in_pilot_293 ||
        !pilot_current_group() || g_pilot_detail_active || g_pilot_2a7_active ||
        *(uint32_t *)(g_layout_293 + APPFW_LAYOUT_ITEM_SIZE + 0x2c) != 378u ||
        g_api->memory_patch(divisor, &four, &seven, 4) != PILOT_STATUS_OK) {
        g_orig_view_update_293(view, flag);
        return;
    }
    int ok = g_api->memory_patch(rows, &four, &seven, 4) == PILOT_STATUS_OK;
    if (ok) {
        static int logged;
        if (!logged) { logged=1; ui_log("FX30_LIST_7 rows=7"); }
        g_orig_view_update_293(view, flag);
    }
    if (ok && g_api->memory_patch(rows, &seven, &four, 4) != PILOT_STATUS_OK) failed = 1;
    if (g_api->memory_patch(divisor, &seven, &four, 4) != PILOT_STATUS_OK) failed = 1;
    if (failed) ui_log("PILOT_UI_ERR list restore failed");
    if (!ok) g_orig_view_update_293(view, flag);
}

'''+a)
edit('    if (g_orig_view_update_293)\n        g_orig_view_update_293(view, flag);','    if (g_orig_view_update_293)\n        pilot_draw_list(view, flag);')
edit('        g_orig_view_update_293(g_active_293_view, 1u);','        pilot_draw_list(g_active_293_view, 1u);')
p.write_text(s)
