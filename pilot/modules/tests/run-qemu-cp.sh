#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for t in raw raw_selectors looks video_menu recording og_cp; do
    aarch64-linux-gnu-gcc -O2 -Wall -Wextra -Werror -std=c11 -DPILOT_MODEL_FX30 \
        -I../../upstream/patch -I../../upstream/modules/menu_ui "test_$t.c" \
        -rdynamic -pthread -ldl -o "$tmp/$t"
    "${QEMU_AARCH64:-qemu-aarch64}" -L /usr/aarch64-linux-gnu "$tmp/$t"
done
