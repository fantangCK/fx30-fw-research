#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for name in raw raw_selectors raw_syncwrite looks recording og_cp video_menu guard57 checks fan probes; do
    cc -std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -I../../upstream/patch \
       -I../../upstream/modules/menu_ui "test_$name.c" -rdynamic -pthread -ldl -o "$tmp/$name"
    "$tmp/$name"
done
# Compile the official fixture against its matching menu implementation unchanged.
ui=../../upstream/modules/menu_ui
cc -std=c11 -O2 -DPILOT_MODEL_FX30 -I"$ui/tests" -I"$ui" -I../../upstream/patch -I../../upstream/sdk "$ui/tests/test_navigation.c" -rdynamic -pthread -ldl -o "$tmp/navigation"
"$tmp/navigation"
if [[ $# -gt 0 ]]; then
    python3 ../opengate/gen_record_banks.py "$1" > "$tmp/record_banks.h"
    diff -u --strip-trailing-cr ../opengate/record_banks.h "$tmp/record_banks.h"
    echo 'OK: stock FX30 6.01 descriptor tables'
fi
