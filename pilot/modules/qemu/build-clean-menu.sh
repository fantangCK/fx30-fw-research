#!/bin/bash
# Build from the frozen FX30 Menu UI source, never edit the upstream checkout.
set -euo pipefail
src=${1:?FX30 source root}
out=${2:?output so}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/modules"
cp -r "$src/modules/menu_ui" "$tmp/modules/"
for d in patch sdk modules/pilot_canvas; do ln -s "$(realpath -m "$src/$d")" "$tmp/$d"; done
export PILOT_MODEL=fx30 AARCH64_CC=${AARCH64_CC:-aarch64-linux-gnu-gcc}
ui=$tmp/modules/menu_ui
bash "$ui/build.sh" "$tmp/base.so"
echo "da953d82bc0455ce7555d7d70a9bf559fec295a6f17090b4232e4b5b27e10af2  $tmp/base.so" | sha256sum -c -
python3 - "$ui/pilot_menu_ui.c" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1]); s=p.read_text()
anchor='        if (rid == PILOT_BUSY_MSG_RID && pilot_busy_is_active()) {'
if s.count(anchor)!=1: raise SystemExit('unexpected RID hook')
s=s.replace(anchor,'''        /* FX30 6.01 screen 293: stock help labels, slots 2..5.
         * Native updates can rebind them after the layout was cloned. */
        if ((rid == 0x020061bdu || rid == 0x020061bau || rid == 0x02006072u) &&
            g_in_pilot_293 && !g_pilot_detail_active && !g_pilot_2a7_active &&
            pilot_current_group()) {
            g_orig_set_string_cstr(sprite, "");
            return;
        }
'''+anchor)
def edit(a,b):
    global s
    if s.count(a)!=1: raise SystemExit('unexpected FX30 source: '+a)
    s=s.replace(a,b)
# Match the simulator manifest, without changing the module SONAME or SDK.
a='    PilotStatus st = register_options_locked(module_name, options, option_count);'
edit(a,'''    if (!strcmp(module_name, "pilot_videomodel.so")) module_name = "opengate.so";
    if (!strcmp(module_name, "pilot_checks.so")) module_name = "checks.so";
    if (!strcmp(module_name, "pilot_playback.so")) module_name = "playback.so";
    if (!strcmp(module_name, "pilot_looks.so")) module_name = "looks.so";
'''+a)
# Resolve display names on every refresh; registry and FAT keys stay unchanged.
a='    format_list_label_truncated(g_mod_list_labels[i],'
edit(a,'''    static const struct { const char *key, *title; } titles[] = {
        {"menuui.so", "Pilot Menu Settings"},
        {"opengate.so", "Video Settings"},
        {"playback.so", "Playback and Display"},
        {"looks.so", "Creative Looks"},
        {"raw.so", "RAW File Type"},
        {"burst.so", "Continuous Shooting"},
        {"fan.so", "Fan Control"},
        {"checks.so", "System Diagnostics"},
        {"cspd.so", "Memory Card Speed"},
    };
    for (size_t n = 0; n < sizeof(titles)/sizeof(titles[0]); ++n) {
        if (!strcmp(g_mod_names[i], titles[n].key)) {
            snprintf(g_mod_titles[i], sizeof(g_mod_titles[i]), "%s", titles[n].title);
            break;
        }
    }
'''+a)
edit('NULL, g_mod_titles[i],\n                                PILOT_LIST_TITLE_MAX_COLS);',
     'NULL, g_mod_titles[i], 32u);')
a='    (void)active_opt_array(mod_idx, &opts, &opt_cnt);'
edit(a,'''    if (!strcmp(g_mod_names[mod_idx], "opengate.so") && !g_opt_sub_depth) {
        void (*refresh)(void) = (void (*)(void))dlsym(RTLD_DEFAULT, "pilot_og_refresh_menu_v1");
        if (refresh) refresh();
    }
'''+a)
edit('NULL, lbl, PILOT_LIST_TITLE_MAX_COLS);','NULL, lbl, !strcmp(g_mod_names[mod_idx], "opengate.so") ? 28u : PILOT_LIST_TITLE_MAX_COLS);')
a='        refresh_module_ui_strings(i);'
edit('++i) {\n'+a+'\n\n        g_module_detail_comps','''++i) {
        if (!strcmp(g_mod_names[i], "fwverify.so") ||
            !strcmp(g_mod_names[i], "pilot_fwverify.so")) continue;
        refresh_module_ui_strings(i);
        if (!strcmp(g_mod_names[i], "opengate.so") && !find_module_opt_reg(g_mod_names[i])) continue;

        g_module_detail_comps''')
start=s.index('    g_root_components[count++]',s.index('    size_t count = 0;',s.index('static const PilotUiPage *build_root_page(void *user)\n{')))
end=s.index('    for (size_t i = 0;',start)
version=s[start:end]; s=s[:start]+s[end:]
a='    g_pilot_root_page.component_count = count;'
edit(a,'    if (count < PILOT_LIST_ITEMS_MAX) {\n'+version+'    }\n'+a)
edit('static void ui_log(const char *msg)\n{', '#include <unistd.h>\nstatic void ui_log(const char *msg)\n{\n    if (msg) { if (write(2,msg,strlen(msg)) > 0 && write(2,"\\n",1) < 0) {} }')
a='    void *ret = g_orig_view_factory_293(buf, arg1, arg2, pool_idx,'
edit(a,'    ui_log(patched ? "Pilot layout OK" : "Pilot layout failed");\n'+a)
# Root order differs from the upstream catalog: never infer a row from its index.
edit('        g_root_components[0].label = s->version_title;',
     '        g_root_components[g_pilot_root_page.component_count-1].label = s->version_title;')
edit('        g_root_components[i + 1u].value =\n            g_mod_enabled[i] ? s->toggle_on : s->toggle_off;',
     '''        for (size_t r=0; r<g_pilot_root_page.component_count; ++r)
            if (g_root_components[r].label == g_mod_list_labels[i])
                g_root_components[r].value = g_mod_enabled[i] ? s->toggle_on : s->toggle_off;''')
edit('''                if (idx + 1u < PILOT_LIST_ITEMS_MAX) {
                    g_root_components[idx + 1u].value = en_val;
                    if (g_active_page == &g_pilot_root_page)
                        g_list_val_strings[idx + 1u] = en_val;
                }''','''                for (size_t r=0; r<g_pilot_root_page.component_count; ++r) {
                    if (g_root_components[r].label != g_mod_list_labels[idx]) continue;
                    g_root_components[r].value = en_val;
                    if (g_active_page == &g_pilot_root_page) g_list_val_strings[r] = en_val;
                }''')
p.write_text(s)
PY
python3 "$(dirname "$0")/../../tools/menu_rows.py" "$ui/pilot_menu_ui.c"
bash "$ui/build.sh" "$out"
