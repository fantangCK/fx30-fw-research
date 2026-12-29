#!/usr/bin/env bash
# Host only. The constructor in quality.c must never access host /dev/mem.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc=(gcc -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections
    -Wl,--gc-sections -fsanitize=undefined,bounds -fno-sanitize-recover=all)
lab=(-DRAMFX_OG4_HS422_LAB=1)
og=../modules/camera/og-menu
printf '%s\n' 'int __wrap_open(const char *p,int f,...){(void)p;(void)f;return -1;}' > "$out/noio.c"
quality=(-Wl,--wrap=open "$out/noio.c" ../modules/capture/quality.c)
"${cc[@]}" "${lab[@]}" og4-hs50.c "${quality[@]}" "$og/og4-menu-transaction.c" -o "$out/route"
"${cc[@]}" "${lab[@]}" og4-hs50-guard.c -o "$out/guard"
"${cc[@]}" "${lab[@]}" og4-hs50-reset.c "$og/og4-profile.c" "$og/og4-cp-adapter.c" "$og/og4-menu-transaction.c" -o "$out/reset"
"${cc[@]}" og4-order.c -o "$out/order"
"${cc[@]}" video-rates.c "${quality[@]}" -o "$out/rates"
for t in route guard reset order rates; do "$out/$t"; done
echo "HS50 host checks passed"
