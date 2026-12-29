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
edit('        g_root_components[0].label = s->version_title;',
     '        for(size_t k=0;k<FX_GROUPS;k++) g_root_components[k].label=g_menu_lang==PILOT_LANG_ZH?fx_groups[k].zh:fx_groups[k].en;')
# Show only the action or its latest result, not SDK click counters.
edit('        snprintf(val_out, val_cap, "%.24s (%d)", act, opt->value);',
     '        format_list_label_truncated(val_out,val_cap,NULL,act,24u);')
# Keep Sony's visible row for focus/return, but use the registered owner and
# original option pointer for both inline actions and late picker callbacks.
anchor='static int pilot_handle_opt_list_click(void *ctrl, size_t row_idx)'
start=s.index('    size_t mod_idx = (size_t)(uintptr_t)g_active_page->user_data;',s.index(anchor))
end=s.index('    const PilotUiComponent *c =',start)
edit(s[start:end], """    size_t mod_idx = (size_t)(uintptr_t)g_active_page->user_data;
    if (fx_category(g_active_page)) {
        const PilotUiComponent *row=&g_active_page->components[row_idx];
        if (row->target_page) return 0;
        if (row->kind!=PILOT_UI_COMP_TOGGLE || mod_idx>=FX_GROUPS || row_idx>=FX_ROWS) return 1;
        const FxRow *r=fx_visible_row(mod_idx,row_idx);
        size_t owner=fx_owner(r->module);
        PilotUiOption *source=fx_find(r,owner);
        if (!source) return 1;
        if (mod_idx==0 && row_idx==3) {
            if (source->kind==PILOT_UI_OPT_ENUM && source->on_change && source->choice_count &&
                source->choices && source->choices[0] && (!strcmp(source->choices[0],"Standard") || !strcmp(source->choices[0],"标准"))) {
                source->value=0;
                source->on_change(source,source->user);
                g_lang_list_dirty=1;
                pilot_refresh_language_rows();
                if(g_active_293_view) pilot_293_view_update_hook(g_active_293_view,1u);
            }
            return 1;
        }
        mod_idx=owner;
    }
    if (mod_idx >= g_mod_count) return 0;

""")
for ret in ('return;', 'return 1;'):
    old='    if (!active_opt_array(mod_idx, &opts, &opt_cnt) || row_idx >= opt_cnt)\n        '+ret+'\n    PilotUiOption *opt = &opts[row_idx];'
    edit(old, """    PilotUiOption *opt=NULL;
    if (fx_category(g_active_page)) {
        size_t group=(uintptr_t)g_active_page->user_data;
        if(group<FX_GROUPS && row_idx<FX_ROWS && row_idx<g_active_page->component_count) {
            const FxRow *r=fx_visible_row(group,row_idx);
            if(fx_owner(r->module)==mod_idx) opt=fx_find(r,mod_idx);
        }
    } else if(active_opt_array(mod_idx,&opts,&opt_cnt) && row_idx<opt_cnt) opt=&opts[row_idx];
    if(!opt) """+ret)
edit('        g_saved_root_item = item_id;', '        if(g_active_page==&g_pilot_root_page) g_saved_root_item = item_id;')
a='    g_pending_list_page = &g_pilot_root_page;\n    g_page_stack_depth = 0;\n    g_return_list_page = &g_pilot_root_page;\n    g_return_list_item = g_saved_root_item;'
edit(a,"""    g_return_list_page = &g_pilot_root_page;
    g_return_list_item = g_saved_root_item;
    if(g_active_page==&fx_pages[FX_MANAGE]) {
        g_return_list_page=&fx_pages[FX_SETTINGS];
        g_return_list_item=PILOT_ITEM_ID_BASE+3u;
    } else if(g_active_page && g_active_page->build_dynamic==build_module_opt_list_page) {
        g_return_list_page=&fx_pages[FX_MANAGE];
        g_return_list_item=PILOT_ITEM_ID_BASE+(uint32_t)fx_manage_row[(uintptr_t)g_active_page->user_data];
    }
    g_pending_list_page=g_return_list_page;
    g_page_stack_depth=g_return_list_page!=&g_pilot_root_page;""")
# Import local CL handlers into the disposable FX30 SDK copy. Live view
# already owns setString(char const*); chain it rather than patching twice.
local = Path(__file__).resolve().parents[1] / 'modules/menu_ui'
hooks = (local / 'menu_hooks.inc').read_text()
begin, end = '/* BEGIN FX30 CL */', '/* END FX30 CL */'
cl = hooks.split(begin)[1].split(end)[0]
(p.parent / 'menu_cl_labels.inc').write_bytes((local / 'menu_cl_labels.inc').read_bytes())
anchor = '#include "pilot_lv_ui.inc"'
edit(anchor, cl + anchor)
rid = 'static void pilot_set_string_rid_hook(void *sprite, uint32_t rid)\n{'
edit(rid, rid + '\n    if (pilot_cl_render_rid(sprite, rid)) return;')
widget = p.parent / 'pilot_lv_text_widget.inc'
w = widget.read_text()
call = '    g_orig_set_string_cstr(sprite, text);'
if w.count(call) != 1:
    raise SystemExit('unexpected FX30 live-view text hook')
# Add a short-lived fallback only to the frozen FX30 Live View widget.
anchor = '    int canvas_active = lv_canvas_is_active();'
visible = '    uint8_t visible = param[LV_TEXT_VISIBLE_OFF];'
if w.count(anchor) != 1 or w.count(visible) != 1:
    raise SystemExit('unexpected Live View priority hooks')
w = (Path(__file__).with_name('menu_temp.inc').read_text() + '\n' + w)
w = w.replace(anchor, anchor + """
    int thermal = !active && !canvas_active && fx30_temp_snapshot(text,sizeof text);
    if (thermal) active=1;""")
w = w.replace(visible, visible + '\n    if (thermal && visible) goto done;')
widget.write_text(w.replace(call, '    pilot_set_string_cstr_hook(sprite, text);'))
# UI preferences are independent of the SDK module manifest and legacy language file.
a=s.index('static int save_lang_config_fsys(')
b=s.index('static int read_json_str_field',a)
edit(s[a:b],Path(__file__).with_name('menu_settings.inc').read_text()+'\n')
edit('    load_lang_config_fsys();','    load_lang_config_fsys();\n    fx_load_settings(); fx_sync_prefs();')
edit('    g_menu_lang = next;\n    int saved = save_lang_config_fsys(next);','''    int saved=fx_save_settings(next,fx_boot,fx_osd);
    opt->value=g_menu_lang;''')
anchor='static const PilotUiPage *build_root_page(void *user)\n{'
edit(anchor,'''static void fx_pref_change(PilotUiOption *opt,void *unused)
{
    (void)unused;
    if(opt==fx_prefs+2) {
        if(opt->value==1 && fx_save_settings(PILOT_LANG_EN,1,1)) {
            refresh_all_ui_language(); g_lang_list_dirty=1;
        }
    } else if(opt==fx_prefs || opt==fx_prefs+1) {
        (void)fx_save_settings(g_menu_lang,opt==fx_prefs ? !!opt->value : fx_boot,
                               opt==fx_prefs+1 ? !!opt->value : fx_osd);
    }
    fx_sync_prefs();
}

'''+anchor)
cycle='        opt->value = (int32_t)(((size_t)cur + 1u) % opt->choice_count);'
edit(cycle,'        if(opt==fx_prefs+2) return 1;\n'+cycle)
lv=p.parent/'pilot_lv_ui.inc'
v=lv.read_text()
for a,b in [('    lv_load_config();','''    lv_load_config();
    if(!fx_has_settings) fx_boot=g_lv_cfg_boot_toast;
    fx_sync_prefs();'''),('|| !g_lv_cfg_boot_toast)','|| !fx_boot)'),('    lv_set_banner_internal(msg, duration_ms);','''    if(!fx_osd) return PILOT_STATUS_DISABLED;
    /* FX30 LiveView lacks CJK glyphs. Keep menu localization off the OSD. */
    for(const unsigned char *c=(const unsigned char *)msg; *c; ++c) {
        if(*c>=0x80) { msg="Check Pilot menu"; break; }
    }
    lv_set_banner_internal(msg, duration_ms);''')]:
    if v.count(a)!=1: raise SystemExit('unexpected SDK toast: '+a)
    v=v.replace(a,b)
lv.write_text(v+'''\nstatic void fx_clear_notification(void) { lv_set_banner_internal(NULL,0u); }\n''')
p.write_text(s)
