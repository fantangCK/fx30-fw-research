"""Transform a temporary copy of the pinned FX30 Pilot UI only."""
from pathlib import Path
import sys
p = Path(sys.argv[1])
s = p.read_text()
def edit(old, new):
    global s
    if s.count(old) != 1:
        raise SystemExit('unexpected frozen SDK menu: ' + old)
    s = s.replace(old, new)

anchor = 'static void refresh_all_ui_language(void)\n{'
edit(anchor, '#include "menu_v3.inc"\n\n' + anchor)
edit('g_root_components[i + 1u].value =\n            g_mod_enabled[i] ? s->toggle_on : s->toggle_off;',
     'fx30_update_value(i,g_mod_enabled[i] ? s->toggle_on : s->toggle_off);')
edit('g_pilot_root_page.component_count = count;',
     'g_pilot_root_page.component_count = fx30_sort_root(count);')
edit('            if (idx - 1 < g_mod_count)\n                return &g_modules_detail_pages[idx - 1];','')
start = s.index('                if (idx + 1u < PILOT_LIST_ITEMS_MAX) {')
end = s.index('                if (g_orig_set_string_cstr)',start)
edit(s[start:end], '                fx30_update_value(idx,en_val);\n')
anchor = '    /* At module top level (depth 0), append Module Info & Enable Switch */'
edit(anchor, '''    /* Language stays at its registered option index. Use native detail pages
     * for restart-based module switches, never emulate live toggles. */
    if (!g_opt_sub_depth && !strcmp(g_mod_names[mod_idx],"pilot_menu_ui.so")) {
        for(size_t i=0;i<g_mod_count && count<PILOT_LIST_ITEMS_MAX;i++) {
            if (!fx30_extension(g_mod_names[i])) continue;
            PilotModOptReg *reg=find_module_opt_reg(g_mod_names[i]);
            if (reg && reg->count) continue;
            g_mod_opt_comps[mod_idx][count++]=(PilotUiComponent){
                .kind=PILOT_UI_COMP_SUBMENU,.label=g_mod_list_labels[i],
                .value=g_mod_enabled[i] ? s->toggle_on : s->toggle_off,
                .target_page=&g_modules_detail_pages[i],
            };
        }
    } else
''' + anchor)
p.write_text(s)
