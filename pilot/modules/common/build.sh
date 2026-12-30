#!/usr/bin/env bash
# Shared FX30 single-source modules. Keep the per-module build.sh entry points.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
name=${1:-}
flags=(-O2)
libs=()
extra=()
model=PILOT_MODEL_FX30
case "$name" in
  looks)
    case "${PILOT_LOOK_TONE:-0}" in
      0) ;;
      1)
        data=${PILOT_TONE_DIR:-$root/../local/modules/looks/dependencies/tone}
        echo "85765b32d3933b38348a49edc5b495d9d2bb7db23b97637267c62846b87697fb  $data/look-engine-data.h" | sha256sum -c -
        flags+=(-DPILOT_LOOK_TONE -DPILOT_TONE_HEADER="\"$(realpath "$data/look-engine-data.h")\"") ;;
      *) echo 'PILOT_LOOK_TONE must be 0 or 1' >&2; exit 2 ;;
    esac ;;
  fan|grid|rawvideo) ;;
  usbssd)
    libs=(-l:libpthread.so.0); flags+=(-Wl,-z,nodelete)
    case ${PILOT_USBSSD_LAN_RO:-0} in
      0) ;;
      1) flags+=(-DPILOT_USBSSD_LAN_RO=1) ;;
      *) echo 'PILOT_USBSSD_LAN_RO must be 0 or 1' >&2; exit 2 ;;
    esac ;;
  lcdcal) libs=(-l:libm.so.6) ;;
  pilot_canvas)
    libs=(-l:libpthread.so.0)
    case ${PILOT_LCDCAL_EMBED:-0} in
      0) ;;
      1) flags+=(-DPILOT_LCDCAL_EMBED=1); extra+=("$root/lcdcal/pilot_lcdcal.c"); libs+=(-l:libm.so.6) ;;
      *) echo 'PILOT_LCDCAL_EMBED must be 0 or 1' >&2; exit 2 ;;
    esac ;;
  precapture)
    libs=(-l:libpthread.so.0)
    case ${PILOT_PHOTO_TRACE:-0} in
      0) ;;
      1) flags+=(-DPILOT_PHOTO_TRACE=1 -Wl,-z,nodelete) ;;
      *) echo 'PILOT_PHOTO_TRACE must be 0 or 1' >&2; exit 2 ;;
    esac ;;
  checks|playback|monitor|menu_layout|sigma_ui) libs=(-l:libpthread.so.0) ;;
  burst|cardspeed)
    model=${PILOT_MODEL_MACRO:-PILOT_MODEL_FX30}
    libs=(-l:libpthread.so.0)
    if [[ $name == burst ]]; then
      flags=(-O3 -ffunction-sections -fdata-sections -Wl,--gc-sections)
    fi ;;
  *) echo "Unsupported module: $name" >&2; exit 2 ;;
esac
if [[ $name == lcdcal || ( $name == pilot_canvas && ${PILOT_LCDCAL_EMBED:-0} == 1 ) ]]; then
  case ${PILOT_LCDCAL_LIVE_LAB:-0} in
    0) ;;
    1) flags+=(-DPILOT_LCDCAL_LIVE_LAB=1 -Wl,-z,nodelete); libs+=(-l:libpthread.so.0) ;;
    *) echo 'PILOT_LCDCAL_LIVE_LAB must be 0 or 1' >&2; exit 2 ;;
  esac
fi
base=pilot_${name#pilot_}
out=${2:-$root/$name/build/$base.so}
mkdir -p "$(dirname "$out")"
dest=$out
stage=$(mktemp -d "$(dirname "$out")/.pilot-build.XXXXXX")
out="$stage/$base.so"
trap 'rm -f -- "$out"; rmdir -- "$stage"' EXIT
sdk="$root/../upstream"
if [[ $name == looks && -n ${PILOT_SDK:-} ]]; then sdk=$PILOT_SDK; fi
"${AARCH64_CC:-aarch64-linux-gnu-gcc}" -std=c11 "${flags[@]}" -march=armv8-a -mno-outline-atomics \
  -fno-stack-protector -fPIC -fvisibility=hidden -Wall -Wextra -Werror -D"$model" \
  -I"$sdk/patch" -I"$sdk/modules/menu_ui" -shared -nostdlib \
  -Wl,-soname,$base.so,--no-undefined,--no-as-needed,--build-id=none,-z,max-page-size=0x1000 \
  "$root/$name/$base.c" "${extra[@]}" -L"${PILOT_A6700_SYSROOT:?}/lib" \
  "${libs[@]}" -l:libdl.so.2 -l:libc.so.6 -lgcc -o "$out"
if [[ $name == burst ]]; then
  "${AARCH64_STRIP:-aarch64-linux-gnu-strip}" --strip-unneeded "$out"
fi
readelf -h "$out" | grep AArch64 >/dev/null
readelf --dyn-syms -W "$out" | grep ' pilot_module_init$' >/dev/null
if readelf -d "$out" | grep '(TEXTREL)' >/dev/null; then
  echo "Text relocation in $out" >&2; exit 1
fi
# Missing camera libraries can silently select the toolchain's newer libc.
# Do not publish an incompatible module, including on single-module builds.
versions=$(readelf -W --version-info "$out" | awk '/Name: GLIBC_/ {print $3}' | sort -u)
if [[ -n $versions && $versions != GLIBC_2.17 ]]; then
  echo "Unsupported GLIBC requirements in $out: $versions (FX30 requires GLIBC_2.17)" >&2
  exit 1
fi
mv -f -- "$out" "$dest"
rmdir -- "$stage"
trap - EXIT
out=$dest
sha256sum "$out"
stat -c '%n %s bytes' "$out"
