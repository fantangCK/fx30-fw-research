#!/usr/bin/env bash
set -euo pipefail
[ "$#" -eq 2 ] || { echo "usage: $0 CAMERA_ROOT MODULE.so" >&2; exit 2; }
ROOT="$(realpath "$1")"; SO="$(realpath "$2")"
READELF="${AARCH64_READELF:-aarch64-linux-gnu-readelf}"
test -r "$SO" || { echo "missing module: $SO" >&2; exit 1; }
test -f "$ROOT/lib/libc.so.6" || { echo "missing camera libc" >&2; exit 1; }
info="$($READELF -h -d -s --version-info --wide "$SO")"
grep -q 'Type:.*DYN' <<<"$info" || { echo "guard: module is not a shared ELF" >&2; exit 1; }
grep -q 'SONAME' <<<"$info" || { echo "guard: missing SONAME" >&2; exit 1; }
if grep -Eq 'GLIBC_2\.(1[89]|[3-9][0-9])' <<<"$info"; then echo "guard: GLIBC newer than 2.17" >&2; exit 1; fi
grep -q 'pilot_module_init' <<<"$info" && { echo "guard: Pilot symbol found in RAMFX module" >&2; exit 1; }
echo "RAMFX module guard OK: $(basename "$SO")"