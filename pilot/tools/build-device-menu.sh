#!/bin/bash
set -euo pipefail
src=$(realpath "$1")
out=$2
export PILOT_MODEL=fx30 AARCH64_CC=aarch64-linux-gnu-gcc
: "${PILOT_SYSROOT:?FX30 root required}"
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
mkdir "$t/modules"; cp -r "$src/modules/menu_ui" "$t/modules/"; ln -s "$src/patch" "$t/patch"
ln -s "$src/modules/pilot_canvas" "$t/modules/pilot_canvas"
ui=$t/modules/menu_ui
cp "$(dirname "$0")/menu_i18n.inc" "$ui/"
cc -std=c11 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -I"$src/patch" -I"$ui" \
    "$(dirname "$0")/../modules/tests/test_menu_i18n.c" -o "$t/test-i18n"
"$t/test-i18n"
bash "$ui/build.sh" "$t/base.so"
echo "da953d82bc0455ce7555d7d70a9bf559fec295a6f17090b4232e4b5b27e10af2  $t/base.so" | sha256sum -c -
python3 - "$ui/pilot_menu_ui.c" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1]); s=p.read_text()
decl='static void refresh_module_ui_strings(size_t i)'
assert s.count(decl)==1
s=s.replace(decl,'static const char *fx30_menu_text(const char *, const char *, int);\n'+decl)
anchor='    format_list_label_truncated(g_mod_list_labels[i],'
assert s.count(anchor)==1
s=s.replace(anchor,'''    static const struct { const char *name, *en, *zh; } labels[]={
        {"pilot_menu_ui.so","Pilot Settings","Pilot 设置"},
        {"pilot_checks.so","System Diagnostics","系统诊断"},
        {"pilot_raw.so","RAW File Type","RAW 文件类型"},
        {"pilot_fan.so","Fan Control","风扇控制"},
        {"pilot_videomodel.so","Video Settings","视频设置"},
        {"pilot_playback.so","Playback and Display","回放与显示"},
        {"pilot_looks.so","Creative Looks","创意外观"},
        {"pilot_burst.so","Continuous Shooting","连拍"},
        {"pilot_cardspeed.so","Media Rate Guard","卡速保护"},
        {"pilot_fwverify.so","Firmware Verify","固件校验"},
        {"pilot_usbssd.so","USB SSD","USB SSD"},
        {"pilot_canvas.so","LCD Canvas","取景画布"},
        {"pilot_menu_layout.so","Menu Layout","菜单布局"},
        {"pilot_lcdcal.so","LCDCal Preview","LCD 校色预览"},
        {"pilot_grid.so","Composition","构图辅助"},
        {"pilot_sigma_ui.so","SigmaUI","快捷菜单"},
        {"pilot_monitor.so","Monitoring Tools","监看工具"},
        {"pilot_precapture.so","Pre-Capture","预拍摄"},
    };
    if (!strcmp(g_mod_names[i],"pilot_sdb.so"))
        snprintf(g_mod_titles[i],sizeof g_mod_titles[i],"%s",
                 fx30_menu_text(g_mod_names[i],"Wireless Debug",g_menu_lang==PILOT_LANG_ZH));
    for (size_t j=0;j<sizeof labels/sizeof labels[0];j++)
        if (!strcmp(g_mod_names[i],labels[j].name))
            snprintf(g_mod_titles[i],sizeof g_mod_titles[i],"%s",g_menu_lang==PILOT_LANG_ZH ? labels[j].zh : labels[j].en);
'''+anchor)
anchor='#include "pilot_ui_option_language.inc"'
assert s.count(anchor)==1 and s.count('PilotOptionText text = pilot_option_text(')==3
s=s.replace(anchor,anchor+'\n#include "menu_i18n.inc"')
s=s.replace('PilotOptionText text = pilot_option_text(', 'PilotOptionText text = fx30_option_text(')
act='        snprintf(val_out, val_cap, "%.24s (%d)", act, opt->value);'
assert s.count(act)==1
s=s.replace(act,'        act = fx30_menu_text(module,act,g_menu_lang==PILOT_LANG_ZH);\n'+act)
# Never silently cycle video pipelines if Sony cannot open the picker.
cycle='        opt->value = (int32_t)(((size_t)cur + 1u) % opt->choice_count);'
assert s.count(cycle)==1
s=s.replace(cycle,'        if (!strcmp(g_mod_names[mod_idx],"pilot_videomodel.so")) return 1;\n'+cycle)
p.write_text(s)
PY
python3 "$(dirname "$0")/menu_rows.py" "$ui/pilot_menu_ui.c"
cp "$(dirname "$0")/../modules/menu_layout/fx_layout.h" "$(dirname "$0")/../modules/sigma_ui/snapshot.h" "$(dirname "$0")/menu_v3.inc" "$ui/"
python3 "$(dirname "$0")/menu_v3.py" "$ui/pilot_menu_ui.c"
cc -std=c11 -DPILOT_MODEL_FX30 -I"$ui/tests" -I"$ui" -I"$src/patch" \
    "$(dirname "$0")/../modules/tests/test_menu_v3.c" -rdynamic -pthread -ldl -o "$t/v3"
layout=$(dirname "$0")/../modules/menu_layout
cc -std=c11 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -I"$src/patch" -I"$ui" \
    -fvisibility=hidden -shared -fPIC "$layout/pilot_menu_layout.c" -pthread -ldl -o "$t/layout.so"
"$t/v3" "$t/layout.so" "$layout/layout.json"
bash "$ui/build.sh" "$t/menu.so"
[[ $(readelf -W --dyn-syms "$t/menu.so" | grep -oE 'GLIBC_[0-9.]+' | sort -u) == GLIBC_2.17 ]]
readelf -W --dyn-syms "$t/menu.so" | grep 'GLOBAL .* pilot_module_model_fx30$'
readelf -W --dyn-syms "$t/menu.so" | grep 'GLOBAL .* pilot_fx30_canvas_host_v1$'
if readelf -W --dyn-syms "$t/menu.so" | grep ' pilot_fx30_opd_'; then exit 1; fi
install -m 0644 "$t/menu.so" "$out"
