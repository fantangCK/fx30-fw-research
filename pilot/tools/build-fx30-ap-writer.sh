#!/usr/bin/env bash
set -euo pipefail

# Pilot-side adapter: leave pilot/upstream untouched, but compile its official
# writer with the FX30 runtime soname. The upstream default is /usr/lib/pilot.so
# (A6700 legacy); FX30 appFw expects /usr/lib/pilot_fx30.so.
root=$(cd "$(dirname "$0")/../.." && pwd)
src="$root/pilot/upstream/patch/pilot_ap_flash.c"
out="$root/pilot/upstream/patch/pilot_ap_flash.so"
cc=${PILOT_CC:-aarch64-linux-gnu-gcc-11}
readelf_bin=${PILOT_READELF:-$(command -v aarch64-linux-gnu-readelf || command -v readelf)}
if ! command -v "$cc" >/dev/null 2>&1 && [ -z "${PILOT_CC:-}" ]; then
  cc=aarch64-linux-gnu-gcc
fi
command -v "$cc" >/dev/null 2>&1 || { echo "missing AArch64 cross compiler: $cc" >&2; exit 2; }
"$cc" -std=c11 -Os -march=armv8-a -fPIC -fvisibility=hidden \
  -fno-stack-protector -fno-builtin -Wall -Wextra -Werror \
  -shared -nostdlib -Wl,-z,max-page-size=4096 -Wl,-z,common-page-size=4096 \
  -Wl,-init,_init -Wl,--no-undefined -Wl,--build-id=none \
  -DPILOT_BOOTSTRAP_PATH=\"/usr/lib/pilot_fx30.so\" \
  -DPILOT_BOOTSTRAP_TMP_PATH=\"/usr/lib/.pilot_fx30.so.tmp\" \
  -o "$out" "$src"
"$readelf_bin" -h "$out" | grep -q AArch64
"$readelf_bin" -d "$out" | grep -q '(INIT)'
if "$readelf_bin" -d "$out" | grep -q '(NEEDED)'; then echo 'unexpected NEEDED' >&2; exit 1; fi
if "$readelf_bin" -d "$out" | grep -q TEXTREL; then echo 'unexpected TEXTREL' >&2; exit 1; fi
python3 - <<PY
from pathlib import Path
b=Path(r"$out").read_bytes()
assert b"/usr/lib/pilot_fx30.so" in b and b"/usr/lib/pilot.so" not in b
print(f"built {len(b)} bytes; FX30 bootstrap path present")
PY
