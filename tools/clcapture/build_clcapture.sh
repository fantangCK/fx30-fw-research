#!/bin/bash
# Build the FX30 CL-capture read-only helper (libJit.so shape).
# Same freestanding aarch64 technique as the kit's build_fx30.sh, but with the
# CL capture header: fx30_clcapture.h forces DUMP=1 and carries the CL region list.
# usage: bash build_clcapture.sh <out.so>   (run in WSL; aarch64-linux-gnu-gcc)
set -e
H="$(cd "$(dirname "$0")" && pwd)"
KIT="$H/../../reference/fx30-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check/helper_fx30"
SEN="${FX30_LIBSENCORE:-/root/fx30/fx30-qemu/runtime/analysis/menu-root/usr/lib/libsencore.so}"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"

[ -f "$SEN" ] || { echo "libsencore.so not found at $SEN (set FX30_LIBSENCORE)" >&2; exit 2; }
[ -f "$KIT/fx30read.c" ] || { echo "kit fx30read.c not found at $KIT" >&2; exit 2; }

OUT="${1:-$H/libJit_clcapture.so}"
# fx30read.c includes EXPECTED_H with quotes: the header dir must be on the include path.
"$CC" -std=gnu11 -O1 -Wall -Wextra -fPIC -shared -nostdlib -ffreestanding \
  -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables \
  -g0 -s -Wl,-soname,libJit.so -Wl,--no-undefined -Wl,-z,now \
  -Wl,-z,max-page-size=4096 \
  -DEXPECTED_H='"fx30_clcapture.h"' -I"$H" \
  "$KIT/fx30read.c" "$SEN" -o "$OUT"
echo "$(sha256sum "$OUT" | cut -d' ' -f1) $(stat -c %s "$OUT") clcapture"
