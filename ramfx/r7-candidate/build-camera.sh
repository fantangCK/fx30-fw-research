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
READELF="${AARCH64_READELF:-aarch64-linux-gnu-readelf}"
test -f "$LIB/libc.so.6" || { echo "missing camera libc under $1/lib" >&2; exit 1; }

# camera-eligible modules (mirrors module.json "camera": true; keep in sync)
MODULES=(menu)

mkdir -p "$2"
for m in "${MODULES[@]}"; do
    src="$HERE/modules/$m"
    [ -f "$src/module.json" ] || { echo "module.json missing for $m" >&2; exit 1; }
    grep -q '"camera": true' "$src/module.json" || { echo "module $m is not camera-eligible" >&2; exit 1; }
    out="$2/ramfx-$m.so"
    "$CC" -std=c11 -Os -fno-asynchronous-unwind-tables -fno-unwind-tables -Wall -Wextra -Werror -fPIC -fvisibility=hidden \
        -DRAMFX_SUBMENU -DRAMFX_CL_LMAT -DRAMFX_SERVICE -DRAMFX_PUREMEM_NO_CTOR -DRAMFX_HD_OS \
        -fno-stack-protector -mno-outline-atomics -shared -nostdlib -Wl,--no-undefined,-z,max-page-size=0x1000 \
        -Wl,-Map,"$2/link.map" -Wl,-soname,"ramfx-$m.so" -o "$out" "$src/og4-profile.c" "$src/native-menu.c" "$src/hd-os.c" "$src/og4-live.c" "$src/og4-menu-transaction.c" "$src/og4-cp-adapter.c" "$src/og4-native-guard.c" "$src/og4-playback.c" "$HERE"/modules/features/*.c \
        -L "$LIB" -l:libdl.so.2 -l:libpthread.so.0 -l:libc.so.6
    # Check the ELF version table with the target tool before publishing.
    versions="$("$READELF" --version-info --wide "$out")"
    top="$(sed -nE 's/.*Name: (GLIBC_[0-9.]+).*/\1/p' <<< "$versions" | sort -Vu | tail -1)"
    if [[ -z "$top" || "$(printf '%s\n' "$top" GLIBC_2.17 | sort -Vu | tail -1)" != GLIBC_2.17 ]]; then
        echo "GLIBC cap violation in $out: ${top:-version table missing}" >&2
        exit 1
    fi
    sha256sum "$out"
done
echo "camera build complete: ${MODULES[*]} (probes excluded)"
