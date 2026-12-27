#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")" && pwd)
case "$1" in fan|looks|playback|checks) name=$1;; *) exit 2;; esac
out=${2:-$root/$name/build/pilot_$name.so}
mkdir -p "$(dirname "$out")"
extra=()
if [[ $name == playback || $name == checks ]]; then extra=(-l:libpthread.so.0); fi
"${AARCH64_CC:-aarch64-linux-gnu-gcc}" -std=c11 -O2 -march=armv8-a -mno-outline-atomics \
  -fno-stack-protector -fPIC -fvisibility=hidden -Wall -Wextra -Werror -DPILOT_MODEL_FX30 \
  -I"$root/../upstream/patch" -I"$root/../upstream/modules/menu_ui" -shared -nostdlib \
  -Wl,-soname,pilot_$name.so,--no-undefined,--no-as-needed,--build-id=none,-z,max-page-size=0x1000 \
  "$root/$name/pilot_$name.c" -L"${PILOT_A6700_SYSROOT:?}/lib" \
  "${extra[@]}" -l:libdl.so.2 -l:libc.so.6 -lgcc -o "$out"
