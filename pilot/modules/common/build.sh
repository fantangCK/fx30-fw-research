#!/usr/bin/env bash
# Shared FX30 single-source modules. Keep the per-module build.sh entry points.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
name=${1:-}
flags=(-O2)
libs=()
model=PILOT_MODEL_FX30
case "$name" in
  looks)
    case "${PILOT_LOOK_TONE:-0}" in
      0) ;;
      1)
        data=${PILOT_TONE_DIR:-$root/../local/tone}
        echo "85765b32d3933b38348a49edc5b495d9d2bb7db23b97637267c62846b87697fb  $data/look-engine-data.h" | sha256sum -c -
        flags+=(-DPILOT_LOOK_TONE -DPILOT_TONE_HEADER="\"$(realpath "$data/look-engine-data.h")\"") ;;
      *) echo 'PILOT_LOOK_TONE must be 0 or 1' >&2; exit 2 ;;
    esac ;;
  fan|usb_storage) ;;
  usbssd)
    case ${PILOT_USBSSD_HOST_LAB:-0} in
      0) ;;
      1) flags+=(-DPILOT_USBSSD_HOST_LAB=1); libs=(-l:libpthread.so.0) ;;
      *) echo 'PILOT_USBSSD_HOST_LAB must be 0 or 1' >&2; exit 2 ;;
    esac ;;
  checks|playback|monitor|precapture) libs=(-l:libpthread.so.0) ;;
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
sdk="$root/../upstream"
if [[ $name == looks && -n ${PILOT_SDK:-} ]]; then sdk=$PILOT_SDK; fi
"${AARCH64_CC:-aarch64-linux-gnu-gcc}" -std=c11 "${flags[@]}" -march=armv8-a -mno-outline-atomics \
  -fno-stack-protector -fPIC -fvisibility=hidden -Wall -Wextra -Werror -D"$model" \
  -I"$sdk/patch" -I"$sdk/modules/menu_ui" -shared -nostdlib \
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
