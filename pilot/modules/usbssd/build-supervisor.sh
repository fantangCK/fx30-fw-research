#!/usr/bin/env bash
# Stage 1A/B core only. Not a Pilot module or a deployable camera daemon.
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
out=${1:?output archive path required}
mkdir -p "$(dirname "$out")"
t=$(mktemp -d)
trap 'rm -f "$t"/{usbssd_daemon.o,usbssd_service.o,check.so,core.a}; rmdir "$t"' EXIT
cc=${AARCH64_CC:-aarch64-linux-gnu-gcc}
for unit in usbssd_daemon usbssd_service; do
    "$cc" -std=c11 -O2 -march=armv8-a -fPIC -fno-stack-protector -mno-outline-atomics \
        -Wall -Wextra -Werror -c "$src/$unit.c" -o "$t/$unit.o"
done
"${AARCH64_AR:-aarch64-linux-gnu-ar}" rcs "$t/core.a" "$t"/*.o
# Check the whole archive against FX30 libc, not the cross compiler's libc.
"$cc" -shared -nostdlib -Wl,--no-undefined,--whole-archive "$t/core.a" -Wl,--no-whole-archive \
    -L"${PILOT_A6700_SYSROOT:?}/lib" -l:libc.so.6 -lgcc -o "$t/check.so"
readelf -h "$t/check.so" | grep AArch64
[[ $(readelf -W -V "$t/check.so" | awk '/Name: GLIBC_/ {print $3}' | sort -u) == GLIBC_2.17 ]]
cp "$t/core.a" "$out"
sha256sum "$out"
