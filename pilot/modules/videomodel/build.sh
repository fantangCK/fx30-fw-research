#!/usr/bin/env bash
# Build pilot_videomodel.so for FX30. Mirrors the menu_ui toolchain settings; also needs menu_ui include path.
# Requires: PILOT_A6700_SYSROOT pointing at the extracted FX30 firmware root
# (the variable name is upstream convention; the FX30 libs live there too).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UPSTREAM="$ROOT/../../upstream"
SYSROOT="${PILOT_A6700_SYSROOT:?set PILOT_A6700_SYSROOT to the extracted firmware root}"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"
MODEL_MACRO="${PILOT_MODEL_MACRO:-PILOT_MODEL_FX30}"
OUT="${1:-$ROOT/build/pilot_videomodel.so}"

EXTRA_DEFS=()
case "${PILOT_OG_HS100_LAB:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG_HS100_LAB=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG_HS100_LAB' >&2; exit 2;;
esac
case "${PILOT_OG_HS200_LAB:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG_HS200_LAB=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG_HS200_LAB' >&2; exit 2;;
esac
case "${PILOT_OG_INTENT_LAB:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG_INTENT_LAB=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG_INTENT_LAB' >&2; exit 2;;
esac
case "${PILOT_OG57_HS422_LAB:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG57_HS422_LAB=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG57_HS422_LAB' >&2; exit 2;;
esac
case "${PILOT_OG57_HS_LAB:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG57_HS_LAB=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG57_HS_LAB' >&2; exit 2;;
esac
case "${PILOT_OG57_LCD_LAB:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG57_LCD_LAB=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG57_LCD_LAB' >&2; exit 2;;
esac
case "${PILOT_OG_UNIFIED:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG_UNIFIED=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG_UNIFIED' >&2; exit 2;;
esac
case "${PILOT_OG57_MOVIE_LAB:-0}" in
    1) EXTRA_DEFS+=(-DPILOT_OG57_MOVIE_LAB=1);;
    0) ;;
    *) echo 'Invalid PILOT_OG57_MOVIE_LAB' >&2; exit 2;;
esac
if [[ "${PILOT_OG50_LAB:-0}" == 1 ]]; then
    EXTRA_DEFS+=(-DPILOT_OG50_LAB=1)
fi
if [[ "${PILOT_OG4_ORDER_LAB:-0}" == 1 ]]; then
    EXTRA_DEFS+=(-DPILOT_OG4_ORDER_LAB=1)
fi
# Allow the 5.7K picker by default; retain the conservative build option.
case "${PILOT_OG57_LAB-1}" in
    0|1) EXTRA_DEFS+=("-DPILOT_OG57_LAB=${PILOT_OG57_LAB-1}");;
    *) echo 'PILOT_OG57_LAB must be 0 or 1' >&2; exit 2;;
esac
if [[ "${PILOT_HS_PROFILE_LAB:-0}" == 1 ]]; then
    EXTRA_DEFS+=(-DPILOT_HS_PROFILE_LAB=1)
fi
if [[ "${PILOT_OG_QEMU_TEST:-0}" == 1 ]]; then
    EXTRA_DEFS+=(-DPILOT_OG_QEMU_TEST=1)
fi
# Experimental: permit proxy while OG is active. Keep opt-in until the
# proxy-specific 3:2 CP geometry sites are independently validated.
if [[ "${PILOT_OG_PROXY_TEST:-0}" == 1 ]]; then
    EXTRA_DEFS+=(-DPILOT_OG_PROXY_TEST=1)
fi

TMP="$(mktemp -d /tmp/pilot-videomodel.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$(dirname "$OUT")"
for src in pilot_videomodel; do
    "$CC" -std=c11 -O2 -march=armv8-a -mno-outline-atomics \
        -fno-stack-protector -fPIC -fvisibility=hidden -Wall -Wextra -Werror \
        -D"$MODEL_MACRO" "${EXTRA_DEFS[@]}" \
        -I "$UPSTREAM/patch" -I "$UPSTREAM/modules/menu_ui" -I "$ROOT" -c "$ROOT/$src.c" \
        -o "$TMP/$src.o"
done

"$CC" -shared -nostdlib -Wl,-soname,pilot_videomodel.so \
    -Wl,--no-undefined -Wl,--no-as-needed -Wl,--build-id=none \
    -Wl,-z,max-page-size=0x1000 \
    -L"$SYSROOT/lib" -o "$OUT" "$TMP/pilot_videomodel.o" \
    -l:libpthread.so.0 -l:libdl.so.2 -l:libc.so.6 -lgcc

readelf -h "$OUT" | grep AArch64 >/dev/null
readelf -sW "$OUT" | grep pilot_module_init >/dev/null
if readelf -d "$OUT" | grep '(TEXTREL)' >/dev/null; then
    echo "text relocation found" >&2
    exit 1
fi
if readelf -VW "$OUT" | grep -Eo 'GLIBC_[0-9.]+' | grep -vFx GLIBC_2.17 >/dev/null; then
    echo "Unsupported GLIBC requirement" >&2
    exit 1
fi
sha256sum "$OUT"
stat -c '%n %s bytes' "$OUT"
