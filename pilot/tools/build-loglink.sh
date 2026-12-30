#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${PILOT_SDK:?path to matching FX30 SDK checkout}"
: "${PILOT_SYSROOT:?path to extracted root}"
: "${CURL_HEADERS:?include directory containing curl/curl.h}"
out=pilot/local/build/current/loglink
mkdir -p "$out"
cc=${AARCH64_CC:-aarch64-linux-gnu-gcc}
"$cc" -std=c11 -O2 -march=armv8-a -mno-outline-atomics -fno-stack-protector -fPIC -fvisibility=hidden -Wall -Wextra -Werror \
  -DPILOT_MODEL_FX30 -DFX30_LOG_LINK -I"$PILOT_SDK/patch" -I"$PILOT_SDK/modules/menu_ui" -idirafter "$CURL_HEADERS" \
  -shared -nostdlib -Wl,-soname,pilot_checks.so,--no-undefined,--no-as-needed,--build-id=none,-z,max-page-size=0x1000 \
  pilot/modules/checks/pilot_checks.c -L"$PILOT_SYSROOT/lib" -L"$PILOT_SYSROOT/usr/lib" \
  -l:libcurl.so.4 -l:libpthread.so.0 -l:libdl.so.2 -l:libc.so.6 -lgcc -o "$out/pilot_checks.so"
readelf -Ws "$out/pilot_checks.so" > "$out/symbols.txt"
grep -w pilot_module_model_fx30 "$out/symbols.txt"
if grep 'GLIBC_' "$out/symbols.txt" | grep -v 'GLIBC_2\.17\b'; then exit 1; fi
readelf -d "$out/pilot_checks.so" | grep NEEDED
sha256sum "$out/pilot_checks.so"
