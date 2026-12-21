#!/usr/bin/env bash
# Link against the guest's glibc and libpthread to avoid newer symbol versions.
set -euo pipefail
source=modules/rawgate/wildcard-fx30.c
defines=()
if [[ "${RAMFX_PB_EXACT:-0}" == 1 ]]; then
    defines+=(-DRAMFX_PB_EXACT -DRAMFX_AVDEC8K_TEST)
fi
if [[ "${RAMFX_CL_RB_TEST:-0}" == 1 ]]; then
    defines+=(-DRAMFX_CL_RB_TEST)
fi
hd_os=0
case "${1:-}" in
    --layout-probe) source=modules/layoutprobe/probe-menu.c; shift ;;
    --entry-preview) source=modules/menu/native-menu.c; shift ;;
    --native-menu) source=modules/menu/native-menu.c; defines+=(-DRAMFX_SUBMENU -DRAMFX_LOOK_LABEL_PREVIEW -DRAMFX_EXPERIMENTAL_HS_AP -DRAMFX_CL_LMAT); shift ;;
    --native-menu-hd-os) source=modules/menu/native-menu.c; defines+=(-DRAMFX_SUBMENU -DRAMFX_LOOK_LABEL_PREVIEW -DRAMFX_EXPERIMENTAL_HS_AP -DRAMFX_CL_LMAT -DRAMFX_QEMU_PLAYBACK -DRAMFX_HD_OS); hd_os=1; shift ;;
    --native-menu-late) source=modules/menu/native-menu.c; defines=(-DRAMFX_SUBMENU -DRAMFX_LOOK_LABEL_PREVIEW -DRAMFX_EXPERIMENTAL_HS_AP -DRAMFX_LATE_INSTALL=20); shift ;;
    --service-shim) source=modules/menu/service-shim.c; shift ;;
    --cp-probe) source=modules/cpprobe/cp-probe.c; shift ;;
esac
if [ "$#" -ne 2 ]; then
    echo "usage: $0 [--layout-probe|--entry-preview|--native-menu|--native-menu-hd-os|--native-menu-late|--service-shim] GUEST_ROOT NEW_OUTPUT_DIRECTORY" >&2
    exit 2
fi

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
LIB="$(realpath "$1/lib")"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"
test -f "$LIB/libpthread.so.0"
test -f "$LIB/libc.so.6"
libs=(-l:libpthread.so.0 -l:libc.so.6)
if [[ "$source" == modules/menu/native-menu.c ]]; then
    libs=(-l:libdl.so.2 -l:libc.so.6)
fi
if [[ "$source" == modules/cpprobe/cp-probe.c || "$source" == modules/menu/service-shim.c ]]; then
    libs=(-l:libpthread.so.0 -l:libdl.so.2 -l:libc.so.6)
fi

extra_sources=()
if [[ "$source" == modules/menu/native-menu.c && " ${defines[*]} " == *" -DRAMFX_SUBMENU "* ]]; then
    extra_sources+=("$HERE"/modules/features/*.c)
    # R7/5.7K OG and in-camera playback transaction backend.
    extra_sources+=("$HERE/modules/menu/og4-profile.c" "$HERE/modules/menu/og4-live.c"
                    "$HERE/modules/menu/og4-menu-transaction.c" "$HERE/modules/menu/og4-cp-adapter.c"
                    "$HERE/modules/menu/og4-native-guard.c" "$HERE/modules/menu/og4-playback.c")
    if (( hd_os )); then
        extra_sources+=("$HERE/modules/menu/hd-os.c")
    fi
    libs+=(-l:libpthread.so.0)
fi
mkdir -- "$2"
out="$2/ramfx.so"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -fPIC -fvisibility=hidden "${defines[@]}" \
    -fno-stack-protector -mno-outline-atomics -shared -nostdlib -Wl,--no-undefined,-z,max-page-size=0x1000 \
    -Wl,-soname,ramfx.so -o "$out" "$HERE/$source" "${extra_sources[@]}" \
    -L "$LIB" "${libs[@]}"
sha256sum "$out"
