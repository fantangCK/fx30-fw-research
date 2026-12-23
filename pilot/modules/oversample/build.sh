#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UPSTREAM="$ROOT/../../upstream"
SYSROOT="${PILOT_A6700_SYSROOT:?set PILOT_A6700_SYSROOT}"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"
OUT="${1:-$ROOT/build/hdos.so}"
TMP="$(mktemp -d /tmp/pilot-oversample.XXXXXX)"; trap 'rm -rf "$TMP"' EXIT
mkdir -p "$(dirname "$OUT")"
"$CC" -std=c11 -O3 -march=armv8-a -mno-outline-atomics -fno-stack-protector -fPIC -fvisibility=hidden -ffunction-sections -fdata-sections -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -I "$UPSTREAM/patch" -I "$UPSTREAM/modules/menu_ui" -c "$ROOT/pilot_oversample.c" -o "$TMP/oversample.o"
"$CC" -shared -nostdlib -Wl,-soname,hdos.so -Wl,--gc-sections -Wl,--no-undefined -Wl,--no-as-needed -Wl,--build-id=none -Wl,-z,max-page-size=0x1000 -L"$SYSROOT/lib" -o "$OUT" "$TMP/oversample.o" -l:libdl.so.2 -l:libc.so.6 -lgcc
"${AARCH64_STRIP:-aarch64-linux-gnu-strip}" --strip-unneeded "$OUT"
readelf -h "$OUT" | grep -q AArch64
readelf -sW "$OUT" | grep -q pilot_module_init
sha256sum "$OUT"
stat -c '%n %s bytes' "$OUT"