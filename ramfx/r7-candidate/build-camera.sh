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
OPT_LEVEL="${RAMFX_OPT_LEVEL:-O3}"
test -f "$LIB/libc.so.6" || { echo "missing camera libc under $1/lib" >&2; exit 1; }

# camera-eligible modules (mirrors module.json "camera": true; keep in sync)
MODULES=(menu)
cl_flags=()
if [[ "${RAMFX_CL_RB_TEST:-0}" == 1 ]]; then
    cl_flags+=(-DRAMFX_CL_RB_TEST)
fi

mkdir -p "$2"
for m in "${MODULES[@]}"; do
    src="$HERE/modules/$m"
    [ -f "$src/module.json" ] || { echo "module.json missing for $m" >&2; exit 1; }
    grep -q '"camera": true' "$src/module.json" || { echo "module $m is not camera-eligible" >&2; exit 1; }
    out="$2/ramfx-$m.so"
    "$CC" "${cl_flags[@]}" -std=c11 -${OPT_LEVEL} -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables -Wall -Wextra -Werror -fPIC -fvisibility=hidden \
        -DRAMFX_SUBMENU -DRAMFX_CL_LMAT -DRAMFX_SERVICE -DRAMFX_PUREMEM_NO_CTOR -DRAMFX_HD_OS \
        -fno-stack-protector -mno-outline-atomics -shared -nostdlib -Wl,--gc-sections,--no-undefined,-z,max-page-size=0x1000 \
        -Wl,-Map,"$2/link.map" -Wl,-soname,"ramfx-$m.so" -o "$out" "$src/og4-profile.c" "$src/native-menu.c" "$src/hd-os.c" "$src/og4-live.c" "$src/og4-menu-transaction.c" "$src/og4-cp-adapter.c" "$src/og4-native-guard.c" "$HERE"/modules/features/*.c \
        -L "$LIB" -l:libdl.so.2 -l:libpthread.so.0 -l:libc.so.6
    "${AARCH64_STRIP:-aarch64-linux-gnu-strip}" --strip-unneeded "$out"
    # Check the ELF version table with the target tool before publishing.
    versions="$("$READELF" --version-info --wide "$out")"
    top="$(sed -nE 's/.*Name: (GLIBC_[0-9.]+).*/\1/p' <<< "$versions" | sort -Vu | tail -1)"
    if [[ -z "$top" || "$(printf '%s\n' "$top" GLIBC_2.17 | sort -Vu | tail -1)" != GLIBC_2.17 ]]; then
        echo "GLIBC cap violation in $out: ${top:-version table missing}" >&2
        exit 1
    fi
    sha256sum "$out"
    bash "$HERE/../tools/verify-camera-module.sh" "$1" "$out"
done
echo "camera build complete: ${MODULES[*]} (probes excluded)"
