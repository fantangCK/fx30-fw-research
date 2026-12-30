"""Transform a temporary copy of the pinned FX30 Pilot UI only."""
from pathlib import Path
import sys
import os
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
# Prepare every module page first. Reserve Version/navigation rows only when
# projecting the current page, never at the expense of the last module.
edit("""    g_root_components[count++] = (PilotUiComponent){
        .kind = PILOT_UI_COMP_SUBMENU,
        .label = s->version_title,
        .target_page = &g_pilot_version_page,
    };""", '')
edit('i < g_mod_count && i + 1u < PILOT_LIST_ITEMS_MAX;', 'i < g_mod_count && i < PILOT_LIST_ITEMS_MAX;')
edit('g_mod_count < PILOT_LIST_ITEMS_MAX - 1u;', 'g_mod_count < PILOT_LIST_ITEMS_MAX;')
start=s.index('        PilotModOptReg *reg = find_module_opt_reg(g_mod_names[i]);\n        g_root_components[count++]')
end=s.index('\n    }',start)
edit(s[start:end], '        ++count;')
# As upstream, page arrows reopen the root rather than entering a module.
anchor='    /* In a module\'s native 0x293 option list, handle inline toggle/enum/action'
edit(anchor,"""    if ((!g_active_page || g_active_page==&g_pilot_root_page) &&
        item_id>=PILOT_ITEM_ID_BASE && item_id<PILOT_ITEM_ID_BASE+g_pilot_root_page.component_count &&
        fx_turn_root(item_id-PILOT_ITEM_ID_BASE)) return pilot_pop_to_root_list(ctrl);

"""+anchor)
anchor='                g_active_page = resolve_page(&g_pilot_root_page);'
edit(anchor,'                fx_page_index=0;\n'+anchor)
edit('g_orig_set_string_cstr(sprite, g_menu_title);',
     'g_orig_set_string_cstr(sprite, g_in_pilot_293 && g_active_page==&g_pilot_root_page ? g_pilot_root_page.title : g_menu_title);')
edit('g_pilot_root_page.component_count = count;',
     'g_pilot_root_page.component_count = fx30_sort_root(count);')
edit('            if (idx - 1 < g_mod_count)\n                return &g_modules_detail_pages[idx - 1];','')
start = s.index('                if (idx + 1u < PILOT_LIST_ITEMS_MAX) {')
end = s.index('                if (g_orig_set_string_cstr)',start)
edit(s[start:end], '                fx30_update_value(idx,en_val);\n')
edit('        g_root_components[0].label = s->version_title;',
     '        fx_refresh_titles();')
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
        if (r==&fx_groups[0].rows[3]) {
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
        if (!strcmp(r->module,"pilot_menu_layout.so")) g_lang_list_dirty=1;
        mod_idx=owner;
    }
    if (mod_idx >= g_mod_count) return 0;

""")
edit('        for (size_t k = 0; k < opt_cnt && count < lim; ++k) {',
     '        while (count < opt_cnt && count < lim) {\n            size_t k=fx_option_source(mod_idx,opts,opt_cnt,count);')
for ret in ('return;', 'return 1;'):
    old='    if (!active_opt_array(mod_idx, &opts, &opt_cnt) || row_idx >= opt_cnt)\n        '+ret+'\n    PilotUiOption *opt = &opts[row_idx];'
    edit(old, """    PilotUiOption *opt=NULL;
    if (fx_category(g_active_page)) {
        size_t group=(uintptr_t)g_active_page->user_data;
        if(group<FX_GROUPS && row_idx<FX_ROWS && row_idx<g_active_page->component_count) {
            const FxRow *r=fx_visible_row(group,row_idx);
            if(fx_owner(r->module)==mod_idx) opt=fx_find(r,mod_idx);
        }
    } else if(active_opt_array(mod_idx,&opts,&opt_cnt) && row_idx<opt_cnt) opt=&opts[fx_option_source(mod_idx,opts,opt_cnt,row_idx)];
    if(!opt) """+ret)
edit('        g_saved_root_item = item_id;', '        if(g_active_page==&g_pilot_root_page) g_saved_root_item = item_id;')
a='    g_pending_list_page = &g_pilot_root_page;\n    g_page_stack_depth = 0;\n    g_return_list_page = &g_pilot_root_page;\n    g_return_list_item = g_saved_root_item;'
edit(a,"""    g_return_list_page = &g_pilot_root_page;
    g_return_list_item = g_saved_root_item;
    if(g_active_page==&fx_pages[FX_MANAGE]) {
        g_return_list_page=&fx_pages[FX_SETTINGS];
        g_return_list_item=PILOT_ITEM_ID_BASE+(uint32_t)fx_settings_manage_row();
    } else if(g_active_page && g_active_page->build_dynamic==build_module_opt_list_page) {
        fx_return_from_options((uintptr_t)g_active_page->user_data);
    }
    g_pending_list_page=g_return_list_page;
    g_page_stack_depth=g_return_list_page!=&g_pilot_root_page;""")
# Keep the seven-row display shortcut on one page. The SDK enable switch
# remains accessible from module management and the ungrouped Pilot root.
edit('    if (g_opt_sub_depth == 0 && count < PILOT_LIST_ITEMS_MAX) {',
     '    if (g_opt_sub_depth == 0 && count < PILOT_LIST_ITEMS_MAX &&\n'
     '        !(opt_cnt==7 && fx_saved_group()==4 && fx_lcd_page(mod_idx))) {')
anchor='            if (opts[k].kind == PILOT_UI_OPT_SUBMENU) {'
edit(anchor+"""
                g_mod_opt_comps[mod_idx][count] = (PilotUiComponent){
                    .kind = PILOT_UI_COMP_TOGGLE,
                    .label = g_mod_opt_labels[mod_idx][count],
                    .value = NULL,""", anchor+"""
                const char *hint=fx_lcd_page(mod_idx) && opts[k].action_text
                    ? fx30_menu_text(g_mod_names[mod_idx],opts[k].action_text,g_menu_lang==PILOT_LANG_ZH) : NULL;
                g_mod_opt_comps[mod_idx][count] = (PilotUiComponent){
                    .kind = PILOT_UI_COMP_TOGGLE,
                    .label = g_mod_opt_labels[mod_idx][count],
                    .value = hint,""")
anchor='    PilotOptionText text = fx30_option_text(g_mod_names[mod_idx], opt);'
edit(anchor,'    if (opt->kind==PILOT_UI_OPT_ACTION && !opt->on_change && fx_lcd_page(mod_idx)) return 1;\n'+anchor)
anchor='        opt->value = opt->value ? 0 : 1;'
edit(anchor,'        if (fx_lcd_page(mod_idx)) return 1;\n'+anchor)
# One-shot commands open at Cancel, but the idle row should describe the action.
anchor='        format_list_label_truncated(val_out, val_cap, NULL, val, 47u);'
edit(anchor,"""        if (module && opt->label && (!strcmp(module,"pilot_canvas.so") || !strcmp(module,"pilot_lcdcal.so"))) {
            if (!strcmp(opt->label,"Copy Profile")) val=g_menu_lang==PILOT_LANG_ZH?"选择目标":"Choose...";
            if (!strcmp(opt->label,"Restore Defaults") || !strcmp(opt->label,"Reload Profile") || !strcmp(opt->label,"Full LCD Red"))
                val=g_menu_lang==PILOT_LANG_ZH?"确认…":"Confirm...";
        }
"""+anchor)
# Never commandeer Sony cursor keys. Only a confirmed picker changes a value.
# A profile switch, rollback or save may invalidate several visible rows.
anchor='    if (opt->on_change)\n        opt->on_change(opt, opt->user);\n'
edit(anchor+'    format_option_list_value(g_mod_opt_values[mod_idx][row_idx],',
     anchor+'    if (fx_lcd_page(mod_idx)) { g_lang_list_dirty=1; pilot_refresh_language_rows(); }\n'
     '    format_option_list_value(g_mod_opt_values[mod_idx][row_idx],')
edit(anchor+'    if (g_lang_list_dirty) {',
     anchor+'    if (fx_lcd_page(mod_idx)) g_lang_list_dirty=1;\n    if (g_lang_list_dirty) {')
edit('            : g_mod_titles[mod_idx];',
     '            : fx_lcd_page(mod_idx) ? (g_menu_lang==PILOT_LANG_ZH ? "LCD 校色" : "LCD Calibration") : g_mod_titles[mod_idx];')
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
if os.environ.get('PILOT_LCDCAL_LIVE_LAB') == '1':
    # Native LCD updates only. Never count a cached presenter, forced repaint or EVF.
    update = '    g_orig_lv_lcd_update(presenter, flag);'
    if w.count(update) != 1:
        raise SystemExit('unexpected FX30 native LCD hook')
    # Playback has no LV callback. Expose Pilot menu presence as a separate
    # veto, not as proof of which native page is on screen.
    edit('static int g_in_pilot_293;', 'static _Atomic int g_in_pilot_293;')
    w = """static unsigned fx_lcd_updates;
__attribute__((visibility("default"))) int pilot_fx30_lcd_menu_v1(void)
{
    return g_in_pilot_293;
}
__attribute__((visibility("default"))) unsigned pilot_fx30_lcd_updates_v1(void)
{
    return __atomic_load_n(&fx_lcd_updates, __ATOMIC_ACQUIRE);
}
""" + w.replace(update, update + """
    if (presenter && !g_in_pilot_293)
        __atomic_add_fetch(&fx_lcd_updates, 1u, __ATOMIC_RELEASE);""")
call = '    g_orig_set_string_cstr(sprite, text);'
if w.count(call) != 1:
    raise SystemExit('unexpected FX30 live-view text hook')
# Add a short-lived fallback only to the frozen FX30 Live View widget.
anchor = '    int canvas_active = lv_canvas_is_active();'
visible = '    uint8_t visible = param[LV_TEXT_VISIBLE_OFF];'
if w.count(anchor) != 1 or w.count(visible) != 1:
    raise SystemExit('unexpected Live View priority hooks')
render_lock = '    pthread_mutex_lock(&g_lv_render_lock);'
if w.count(render_lock) != 1:
    raise SystemExit('unexpected Live View render lock')
lock_decl = 'static pthread_mutex_t g_lv_render_lock = PTHREAD_MUTEX_INITIALIZER;'
if w.count(lock_decl)!=1:
    raise SystemExit('unexpected LCD lock declaration')
w = Path(__file__).with_name('menu_temp.inc').read_text() + '\n' + w
w = w.replace(lock_decl, lock_decl + '\n' + Path(__file__).with_name('menu_canvas_host.inc').read_text())
w = w.replace(anchor, anchor + """
    if (is_evf) canvas_active=0;
    int thermal = !active && !canvas_active && fx30_temp_snapshot(text,sizeof text);
    if (thermal) active=1;""")
# Reuse the validated LCD widget and the SDK's blank host pass. Do not
# replace a native guide with a blank string. Off still needs a final pass.
attach = '    lv_canvas_attach(widget, is_evf);'
if w.count(attach) != 1:
    raise SystemExit('unexpected Canvas attach')
w = w.replace(attach, '').replace(visible, visible + """
    if (canvas_active) lv_canvas_attach(widget, is_evf);
    if ((thermal || (canvas_active && !active)) && visible) goto done;""")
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
edit(cycle,'        if(opt==fx_prefs+2 || fx_lcd_page(mod_idx)) return 1;\n'+cycle)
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
