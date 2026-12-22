#!/usr/bin/env bash
# Build a local, reviewable SD candidate. Never mount or write a card.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${PILOT_A6700_SYSROOT:?set PILOT_A6700_SYSROOT to the FX30 sysroot}"
export AARCH64_CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}" PILOT_MODEL=fx30 PILOT_MODEL_MACRO=PILOT_MODEL_FX30
export PILOT_SYSROOT="$PILOT_A6700_SYSROOT" PILOT_STILLS_QEMU=0 PILOT_OG_QEMU_TEST=0
out=local/sync/device
mkdir -p "$out"
bash upstream/modules/menu_ui/build.sh "$out/pilot_menu_ui.so"
bash modules/stills/build.sh "$out/pilot_stills.so"
bash modules/opengate/build.sh "$out/pilot_opengate.so"
for name in fan adc14 looks; do
    bash "modules/$name/build.sh" "$out/pilot_$name.so"
done
cd "$out"
for file in pilot_menu_ui.so pilot_stills.so pilot_opengate.so pilot_fan.so pilot_adc14.so pilot_looks.so; do
    readelf -Ws "$file" | grep -w pilot_module_model_fx30 >/dev/null
    readelf -Ws "$file" | grep -w pilot_module_init >/dev/null
    versions=$(readelf -VW "$file" | grep -Eo 'GLIBC_[0-9.]+' | sort -u)
    [[ "$versions" == GLIBC_2.17 ]] || { echo "Unexpected $file ABI: $versions" >&2; exit 1; }
done
printf '%s\n' '{"modules":["pilot_menu_ui.so","pilot_stills.so","pilot_opengate.so","pilot_fan.so","pilot_adc14.so","pilot_looks.so"]}' > modules.json
sha256sum modules.json pilot_menu_ui.so pilot_stills.so pilot_opengate.so pilot_fan.so pilot_adc14.so pilot_looks.so > SHA256SUMS
sha256sum -c SHA256SUMS
