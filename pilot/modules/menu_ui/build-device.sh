#!/usr/bin/env bash
# Build the LOCAL FX30 menu_ui fork. The upstream checkout is used read-only
# as the frozen SDK (sdk/ + patch/); all editable sources live in this directory.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
UPSTREAM="${PILOT_UPSTREAM:-$REPO/pilot/upstream}"
OUT="${1:-$REPO/pilot/local/build/pilot_menu_ui.so}"

TMP="$(mktemp -d /tmp/pilot-menuui-local.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/tree/modules"
ln -s "$(realpath "$UPSTREAM/sdk")" "$TMP/tree/sdk"
ln -s "$(realpath "$UPSTREAM/patch")" "$TMP/tree/patch"
cp -a "$HERE" "$TMP/tree/modules/menu_ui"
ln -s "$(realpath "$UPSTREAM/modules/pilot_canvas")" "$TMP/tree/modules/pilot_canvas"
rm -f "$TMP/tree/modules/menu_ui/build-device.sh"

export CPATH=/tmp/fxshim AARCH64_CC=aarch64-linux-gnu-gcc
export PILOT_A6700_SYSROOT="${PILOT_A6700_SYSROOT:-/root/fx30/fx30-qemu/runtime/analysis/menu-root}"
bash "$TMP/tree/modules/menu_ui/build.sh" "$OUT"
