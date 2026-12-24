#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for name in stills recording fan probes; do
    cc -std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -I../../upstream/patch \
       -I../../upstream/modules/menu_ui "test_$name.c" -rdynamic -pthread -ldl -o "$tmp/$name"
    "$tmp/$name"
done
# Use the same assertions with the target's native detail-page layout slots.
ui=../../upstream/modules/menu_ui
sed -e 's/7u \* APPFW_CTRL_ITEM_SIZE/DETAIL_UPDATE_BG_IDX * APPFW_CTRL_ITEM_SIZE/g' \
    -e 's/7u \* APPFW_LAYOUT_ITEM_SIZE/DETAIL_UPDATE_BG_IDX * APPFW_LAYOUT_ITEM_SIZE/g' \
    -e 's/12u \* APPFW_LAYOUT_ITEM_SIZE/DETAIL_UPDATE_LBL_IDX * APPFW_LAYOUT_ITEM_SIZE/g' \
    -e 's/test_index = 7u;/test_index = DETAIL_UPDATE_BG_IDX;/' \
    -e 's/g_opt_setting_desc + 0x40ull/g_opt_setting_desc + 0x34ull/' \
    -e '/pilot_2a7_prepare_choices("Aspect Mode"/a\    g_pilot_2a7_active = 1;' \
    "$ui/tests/test_navigation.c" > "$tmp/navigation.c"
cc -std=c11 -O2 -DPILOT_MODEL_FX30 -I"$ui/tests" -I"$ui" -I../../upstream/patch -I../../upstream/sdk "$tmp/navigation.c" -rdynamic -pthread -ldl -o "$tmp/navigation"
"$tmp/navigation"
if [[ $# -gt 0 ]]; then
    python3 ../opengate/gen_record_banks.py "$1" > "$tmp/record_banks.h"
    diff -u --strip-trailing-cr ../opengate/record_banks.h "$tmp/record_banks.h"
    echo 'OK: stock FX30 6.01 descriptor tables'
fi
