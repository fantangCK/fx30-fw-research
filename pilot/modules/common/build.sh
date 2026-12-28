#!/usr/bin/env bash
# Shared FX30 single-source modules. Keep the per-module build.sh entry points.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
name=${1:-}
flags=(-O2)
libs=()
model=PILOT_MODEL_FX30
case "$name" in
  looks|fan) ;;
  checks|playback) libs=(-l:libpthread.so.0) ;;
  burst|cardspeed)
    model=${PILOT_MODEL_MACRO:-PILOT_MODEL_FX30}
    libs=(-l:libpthread.so.0)
    if [[ $name == burst ]]; then
      flags=(-O3 -ffunction-sections -fdata-sections -Wl,--gc-sections)
    fi ;;
  *) echo "Unsupported module: $name" >&2; exit 2 ;;
esac
out=${2:-$root/$name/build/pilot_$name.so}
mkdir -p "$(dirname "$out")"
"${AARCH64_CC:-aarch64-linux-gnu-gcc}" -std=c11 "${flags[@]}" -march=armv8-a -mno-outline-atomics \
  -fno-stack-protector -fPIC -fvisibility=hidden -Wall -Wextra -Werror -D"$model" \
  -I"$root/../upstream/patch" -I"$root/../upstream/modules/menu_ui" -shared -nostdlib \
  -Wl,-soname,pilot_$name.so,--no-undefined,--no-as-needed,--build-id=none,-z,max-page-size=0x1000 \
  "$root/$name/pilot_$name.c" -L"${PILOT_A6700_SYSROOT:?}/lib" \
  "${libs[@]}" -l:libdl.so.2 -l:libc.so.6 -lgcc -o "$out"
if [[ $name == burst ]]; then
  "${AARCH64_STRIP:-aarch64-linux-gnu-strip}" --strip-unneeded "$out"
fi
readelf -h "$out" | grep AArch64 >/dev/null
readelf --dyn-syms -W "$out" | grep ' pilot_module_init$' >/dev/null
if readelf -d "$out" | grep '(TEXTREL)' >/dev/null; then
  echo "Text relocation in $out" >&2; exit 1
fi
sha256sum "$out"
stat -c '%n %s bytes' "$out"
