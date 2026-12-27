#!/usr/bin/env bash
# Build the FX30 6.01 port of pilot_sdb.  This is a local port copy; upstream
# remains unchanged.  Requires an extracted FX30 rootfs in PILOT_FX30_SYSROOT
# (or the repository's conventional PILOT_A6700_SYSROOT variable).
set -euo pipefail

MODULE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UPSTREAM="$(cd "$MODULE_DIR/../../upstream" && pwd)"
OUT="${1:-$MODULE_DIR/build/pilot_sdb.so}"
SYSROOT="${PILOT_FX30_SYSROOT:-${PILOT_A6700_SYSROOT:?set PILOT_FX30_SYSROOT or PILOT_A6700_SYSROOT to the extracted FX30 rootfs}}"
CC="${PILOT_CC:-${AARCH64_CC:-aarch64-linux-gnu-gcc}}"

command -v "$CC" >/dev/null 2>&1 || { echo "compiler $CC not found" >&2; exit 1; }
[ -d "$SYSROOT/lib" ] || [ -d "$SYSROOT/usr/lib" ] || { echo "bad FX30 sysroot: $SYSROOT" >&2; exit 1; }
mkdir -p "$(dirname "$OUT")"

sysroot_flags=()
if [ -d "$SYSROOT/usr/include" ]; then
    sysroot_flags=(-I"$SYSROOT/usr/include")
else
    sysroot_flags=(--sysroot="$SYSROOT")
fi

# Ubuntu 24.04 cross headers map strtol/sscanf to glibc 2.38+ __isoc23_*
# whenever _GNU_SOURCE enables _ISOC2X_SOURCE.  Camera rootfs images do not
# ship development headers, so use a temporary features.h shim that keeps all
# other GNU extensions but does not enable C2X strtol redirection.
SHIM="$(mktemp -d /tmp/fx30-sdb-headers.XXXXXX)"
trap 'rm -rf "$SHIM"' EXIT
mkdir -p "$SHIM/include"
if [ -f /usr/aarch64-linux-gnu/include/features.h ]; then
    sed '/^# define _ISOC2X_SOURCE[[:space:]]1$/d'         /usr/aarch64-linux-gnu/include/features.h > "$SHIM/include/features.h"
    sysroot_flags=(-I"$SHIM/include" "${sysroot_flags[@]}")
fi

"$CC" "${sysroot_flags[@]}" \
    -std=c11 -O2 -march=armv8-a -mno-outline-atomics \
    -fno-stack-protector -fPIC -fvisibility=hidden \
    -Wall -Wextra -Werror -DPILOT_MODEL_FX30 \
    -I"$MODULE_DIR" -I"$UPSTREAM/sdk" -I"$UPSTREAM/patch" \
    -I"$UPSTREAM/modules/menu_ui" -I"$UPSTREAM/tools/runtime" \
    "$MODULE_DIR/pilot_sdb.c" "$UPSTREAM/tools/runtime/pilot_sha256.c" \
    -shared -nostdlib -Wl,--no-undefined -Wl,--no-as-needed \
    -Wl,--build-id=none -Wl,-soname,pilot_sdb.so \
    -L"$SYSROOT/lib" -L"$SYSROOT/usr/lib" -o "$OUT" \
    -l:libpthread.so.0 -l:libdl.so.2 -l:libc.so.6 -lgcc

readelf -h "$OUT" | grep -q AArch64
if readelf -d "$OUT" | grep -q '(TEXTREL)'; then
    echo "TEXTREL found in $OUT" >&2
    exit 1
fi
for sym in pilot_module_init pilot_module_model_fx30; do
    readelf --dyn-syms -W "$OUT" | grep -qF "$sym" || {
        echo "missing exported symbol: $sym" >&2
        exit 1
    }
done
if readelf --dyn-syms -W "$OUT" | grep -q '__isoc23_'; then
    echo "glibc 2.38+ (__isoc23_*) symbols found" >&2
    exit 1
fi
max_glibc="$(readelf -VW "$OUT" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sed 's/^GLIBC_//' | sort -uV | tail -1 || true)"
if [ -n "$max_glibc" ] && [ "$(printf '%s\n' "$max_glibc" 2.25 | sort -V | tail -1)" != "2.25" ]; then
    echo "glibc requirement GLIBC_$max_glibc exceeds camera glibc 2.25" >&2
    exit 1
fi
meta_count="$(grep -ao '@PILOT_META@id=pilot_sdb;ver=0.2.1;' "$OUT" | wc -l | tr -d '[:space:]')"
[ "$meta_count" = "1" ] || { echo "bad PILOT_META count: $meta_count" >&2; exit 1; }
echo "model: fx30"
echo "glibc max: ${max_glibc:-none}"
sha256sum "$OUT"
stat -c '%n %s bytes' "$OUT"
