#!/usr/bin/env bash
# Camera production build: ONLY modules flagged "camera": true in module.json.
# QEMU probes/experiments (cpprobe, layoutprobe, rawgate) are never shipped.
# Links against the camera's glibc so the artifact loads on the real FX30.
set -euo pipefail

usage() { echo "usage: $0 CAMERA_LIB_ROOT OUTPUT_DIR" >&2; exit 2; }
[ "$#" -eq 2 ] || usage

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
LIB="$(realpath "$1/lib")"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"
test -f "$LIB/libc.so.6" || { echo "missing camera libc under $1/lib" >&2; exit 1; }

# camera-eligible modules (mirrors module.json "camera": true; keep in sync)
MODULES=(menu)

mkdir -p "$2"
for m in "${MODULES[@]}"; do
    src="$HERE/modules/$m"
    [ -f "$src/module.json" ] || { echo "module.json missing for $m" >&2; exit 1; }
    grep -q '"camera": true' "$src/module.json" || { echo "module $m is not camera-eligible" >&2; exit 1; }
    out="$2/ramfx-$m.so"
    "$CC" -std=c11 -O2 -Wall -Wextra -Werror -fPIC -fvisibility=hidden -DRAMFX_SUBMENU \
        -fno-stack-protector -mno-outline-atomics -shared -nostdlib -Wl,--no-undefined,-z,max-page-size=0x1000 \
        -Wl,-soname,"ramfx-$m.so" -o "$out" "$src/native-menu.c" "$HERE/modules/puremem/puremem.c" \
        -L "$LIB" -l:libdl.so.2 -l:libpthread.so.0 -l:libc.so.6
    # hard gate: guest glibc is 2.25; never ship artifacts needing 2.34+
    top="$(objdump -T "$out" | grep -o 'GLIBC_2\.[0-9]*' | sort -Vu | tail -1 || true)"
    case "$top" in
        ""|GLIBC_2.1[0-7]|GLIBC_2.[0-9]) ;;
        *) echo "GLIBC cap violation in $out: $top" >&2; rm -f "$out"; exit 1 ;;
    esac
    sha256sum "$out"
done
echo "camera build complete: ${MODULES[*]} (probes excluded)"
