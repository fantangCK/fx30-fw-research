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
defines=()
diagnostics_sources=()
case "${RAMFX_OG4_HS422_LAB:-0}" in
    0) ;;
    1) [[ "${RAMFX_DIAGNOSTICS:-0}" == 1 && "${RAMFX_OG4_ORDER_LAB:-0}" == 0 ]] || {
           echo 'HS422 requires diagnostics and cannot stack with OG4_ORDER_LAB' >&2; exit 2; }
       defines+=(-DRAMFX_OG4_HS422_LAB=1) ;;
    *) echo 'Invalid RAMFX_OG4_HS422_LAB' >&2; exit 2 ;;
esac
if [[ "${RAMFX_OG4_ORDER_LAB:-0}" == 1 ]]; then
    defines+=(-DRAMFX_OG4_ORDER_LAB=1)
fi
if [[ "${RAMFX_OG_MSC_TEST:-0}" == 1 ]]; then
    defines+=(-DRAMFX_OG_MSC_TEST)
fi
if [[ "${RAMFX_WATCH_V8:-0}" == 1 ]]; then
    RAMFX_SELECT_V7=1
    defines+=(-DRAMFX_WATCH_V8)
fi
if [[ "${RAMFX_SELECT_V7:-0}" == 1 ]]; then
    RAMFX_PARAMS_V6=1
    defines+=(-DRAMFX_SELECT_V7)
fi
if [[ "${RAMFX_PARAMS_V6:-0}" == 1 ]]; then
    RAMFX_PARAMS_V5=1
    defines+=(-DRAMFX_PARAMS_V6)
fi
if [[ "${RAMFX_PARAMS_V5:-0}" == 1 ]]; then
    RAMFX_TRACE_V4=1
    defines+=(-DRAMFX_PARAMS_V5)
fi
if [[ "${RAMFX_TRACE_V4:-0}" == 1 ]]; then
    RAMFX_TRACE_V3=1
    defines+=(-DRAMFX_TRACE_V4)
fi
if [[ "${RAMFX_TRACE_V3:-0}" == 1 ]]; then
    [[ "${RAMFX_ADC14_LAB:-0}" == 0 || "${RAMFX_ADC_TRACE_PAIR:-0}" == 1 ]] || exit 2
    RAMFX_SENSOR_TRACE=1
    defines+=(-DRAMFX_TRACE_V3)
fi
if [[ "${RAMFX_SENSOR_TRACE:-0}" == 1 ]]; then
    # Combined menu only by explicit opt-in; trace and writes serialize via run_cp_session.
    [[ "${RAMFX_ADC14_LAB:-0}" == 0 || "${RAMFX_ADC_TRACE_PAIR:-0}" == 1 ]] || exit 2
    RAMFX_SENSOR_LAB=1
    defines+=(-DRAMFX_SENSOR_TRACE)
fi
if [[ "${RAMFX_SENSOR_LAB:-0}" == 1 ]]; then
    [[ "${RAMFX_DIAGNOSTICS:-0}" == 1 ]] || exit 2
    defines+=(-DRAMFX_SENSOR_LAB)
fi
if [[ "${RAMFX_ADC14_LAB:-0}" == 1 ]]; then
    [[ "${RAMFX_DIAGNOSTICS:-0}" == 1 ]] || exit 2
    defines+=(-DRAMFX_ADC14_LAB)
fi
if [[ "${RAMFX_LOOK_SWAP:-0}" == 1 ]]; then
    [[ "${RAMFX_LOOK_TONE:-0}" == 1 && "${RAMFX_DIAGNOSTICS:-0}" == 1 ]] || exit 2
    defines+=(-DRAMFX_LOOK_SWAP -DRAMFX_CL_RB_TEST)
fi
if [[ "${RAMFX_LOOK_RECOVERY:-0}" == 1 ]]; then
    defines+=(-DRAMFX_LOOK_RECOVERY)
fi
if [[ "${RAMFX_DIAGNOSTICS:-0}" == 1 ]]; then
    defines+=(-DRAMFX_DIAGNOSTICS)
    diagnostics_sources=("$HERE/modules/capture/playback/pb-monitor.c")
fi
if [[ "${RAMFX_RELEASE:-0}" == 1 ]]; then defines+=(-DRAMFX_RELEASE); fi
if [[ "${RAMFX_PB_TEST2:-0}" == 1 ]]; then
    [[ "${RAMFX_PB_EXACT:-0}" == 1 ]] || exit 2
    defines+=(-DRAMFX_PB_TEST2)
fi
if [[ "${RAMFX_CL_DIAG:-0}" == 1 ]]; then
    defines+=(-DRAMFX_CL_RB_TEST -DRAMFX_CL_DIAG)
fi
if [[ "${RAMFX_PB_EXACT:-0}" == 1 ]]; then
    defines+=(-flto -DRAMFX_PB_EXACT -DRAMFX_AVDEC8K_TEST)
fi
if [[ "${RAMFX_AVDEC8K_TEST:-0}" == 1 ]]; then defines+=(-DRAMFX_AVDEC8K_TEST); fi
if [[ "${RAMFX_CL_RB_TEST:-0}" == 1 ]]; then defines+=(-DRAMFX_CL_RB_TEST); fi

mkdir -p "$2"
if [[ "${RAMFX_LOOK_TONE:-0}" == 1 ]]; then
    [[ "${RAMFX_DIAGNOSTICS:-0}" == 1 ]] || { echo "Test 5 requires --diagnostics" >&2; exit 2; }
    python3 "$HERE/tools/looks601.py" "${RAMFX_STOCK_CP:?}" "${RAMFX_CL_CAPTURE:?}" --engine "$2/look-engine-data.h"
    defines+=(-DRAMFX_LOOK_CHECK -DRAMFX_LOOK_RECOVERY -DRAMFX_LOOK_TONE -I"$2")
elif [[ "${RAMFX_LOOK_CHECK:-0}" == 1 ]]; then
    [[ "${RAMFX_DIAGNOSTICS:-0}" == 1 ]] || { echo "Use --diagnostics for Look Check" >&2; exit 2; }
    python3 "$HERE/tools/looks601.py" "${RAMFX_STOCK_CP:?}" "${RAMFX_CL_CAPTURE:?}" --checks "$2/look-check-data.h"
    defines+=(-DRAMFX_LOOK_CHECK -DRAMFX_LOOK_RECOVERY -I"$2")
fi
for m in "${MODULES[@]}"; do
    src="$HERE/modules/$m"
    [ -f "$src/module.json" ] || { echo "module.json missing for $m" >&2; exit 1; }
    grep -q '"camera": true' "$src/module.json" || { echo "module $m is not camera-eligible" >&2; exit 1; }
    out="$2/ramfx-$m.so"
    "$CC" "${defines[@]}" -std=c11 -Os -ffunction-sections -fdata-sections -Wall -Wextra -Werror -fPIC -fvisibility=hidden \
        -DRAMFX_SUBMENU -DRAMFX_CL_LMAT -DRAMFX_QEMU_PLAYBACK -DRAMFX_SERVICE -DRAMFX_PUREMEM_NO_CTOR -DRAMFX_HD_OS \
        -I"$src" -I"$HERE/modules/camera/og-menu" -I"$HERE/modules/camera/hd-os" -I"$HERE/modules/capture/playback" -I"$src/diagnostics" \
        -fno-stack-protector -mno-outline-atomics -shared -nostdlib -Wl,--gc-sections,--no-undefined,-z,max-page-size=0x1000 \
        -Wl,-soname,"ramfx-$m.so" -o "$out" "$src/menu-core.c" "$src/menu-actions.c" "$src/menu-feature-runtime.c" "$src/menu-recording.c" "$src/menu-render.c" "$src/menu-loader.c" "$src/menu-service.c" "$HERE/modules/menu/diagnostics/sensor-selector.c" "$HERE/modules/menu/diagnostics/sensor-delta.c" "$HERE/modules/camera/og-menu/og4-profile.c" "$HERE/modules/camera/og-menu/og4-live.c" "$HERE/modules/camera/og-menu/og4-menu-transaction.c" "$HERE/modules/camera/og-menu/og4-cp-adapter.c" "$HERE/modules/camera/og-menu/og4-native-guard.c" "$HERE/modules/camera/og-menu/og4-playback.c" "$HERE/modules/camera/og-menu/og57-pbblock.c" "$HERE/modules/camera/hd-os/hd-os.c" "$HERE"/modules/adc14/*.c "$HERE"/modules/capture/*.c "$HERE"/modules/creative-look/*.c "$HERE"/modules/raw/*.c "$HERE"/modules/camera/*.c "${diagnostics_sources[@]}" \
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

