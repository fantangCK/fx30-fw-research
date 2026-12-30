#!/usr/bin/env bash
# Use the same pinned FX30 ABI and local menu transforms as build-sync.sh.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
export PILOT_SYSROOT="${PILOT_SYSROOT:-${PILOT_A6700_SYSROOT:-/root/fx30/fx30-qemu/runtime/analysis/menu-root}}"
out=${1:-$root/local/build/current/pilot_menu_ui.so}
mkdir -p "$(dirname "$out")"
exec bash "$root/tools/build-device-menu.sh" "${PILOT_SDK:-/root/pilot-port/upstream}" "$out"
