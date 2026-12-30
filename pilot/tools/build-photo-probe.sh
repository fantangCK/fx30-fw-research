#!/usr/bin/env bash
# One-shot diagnostic only, never included in the boot module list.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(python3 -B "$root/tools/local_paths.py" modules precapture results photo_probe --run)/fx30_precheck.so}
mkdir -p "$(dirname "$out")"
stage=$(mktemp -d)
trap 'rm -f -- "$stage/probe.so"; rmdir -- "$stage"' EXIT
bin=$stage/probe.so
"${AARCH64_CC:-aarch64-linux-gnu-gcc}" -std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 \
    -I"$root/upstream/patch" -march=armv8-a -mno-outline-atomics -fno-stack-protector \
    -fPIC -fvisibility=hidden -shared -nostdlib -Wl,--no-undefined,--build-id=none,-z,max-page-size=0x1000 \
    "$root/tools/photo_tact_probe.c" -L"${PILOT_A6700_SYSROOT:?}/lib" -l:libc.so.6 -lgcc -o "$bin"
readelf -h "$bin" | grep AArch64
[[ $(readelf -W --version-info "$bin" | awk '/Name: GLIBC_/ {print $3}' | sort -u) == GLIBC_2.17 ]]
[[ $(readelf -W --dyn-syms "$bin" | awk '$5=="GLOBAL" && $7!="UND" {print $8}') == sdb_probe_main ]]
if readelf -d "$bin" | grep -q TEXTREL; then exit 1; fi
cp "$bin" "$out"
cmp "$bin" "$out"
sha256sum "$out"
