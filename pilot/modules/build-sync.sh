#!/usr/bin/env bash
# Build the complete FX30 Pilot SD package. Never mount or write a card.
# The output is flat because the camera loader resolves /pilot/*.so only.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${PILOT_A6700_SYSROOT:?set PILOT_A6700_SYSROOT to the FX30 sysroot}"
export AARCH64_CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}" PILOT_MODEL=fx30 PILOT_MODEL_MACRO=PILOT_MODEL_FX30
export PILOT_SYSROOT="$PILOT_A6700_SYSROOT" PILOT_STILLS_QEMU=0 PILOT_OG_QEMU_TEST=0
out=${PILOT_SD_OUT:-local/sync/device}
mkdir -p "$out"

declare -a specs=(
  'menu_ui:upstream/modules/menu_ui/build.sh:pilot_menu_ui.so'
  'raw:modules/raw/build.sh:pilot_raw.so'
  'burst:modules/burst/build.sh:pilot_burst.so'
  'cardspeed:modules/cardspeed/build.sh:pilot_cardspeed.so'
  'stills:modules/stills/build.sh:pilot_stills.so'
  'opengate:modules/opengate/build.sh:pilot_opengate.so'
  'oversample:modules/oversample/build.sh:hdos.so'
  'fan:modules/fan/build.sh:pilot_fan.so'
  'adc14:modules/adc14/build.sh:pilot_adc14.so'
  'looks:modules/looks/build.sh:pilot_looks.so'
  'fwverify:modules/fwverify/build.sh:pilot_fwverify.so'
)
declare -a files=()
for spec in "${specs[@]}"; do
    IFS=: read -r _ script file <<<"$spec"
    bash "$script" "$out/$file"
    files+=("$file")
done

cd "$out"

# Loader contract: plain array of filenames; keep this separate from metadata.
printf '%s\n' '{"modules":["pilot_menu_ui.so","pilot_raw.so","pilot_burst.so","pilot_cardspeed.so","pilot_stills.so","pilot_opengate.so","hdos.so","pilot_fan.so","pilot_adc14.so","pilot_looks.so","pilot_fwverify.so"]}' > modules.json
cat > modules.meta.json <<'JSON'
{
  "format": 1,
  "device": "FX30-6.01",
  "groups": [
    {"id":"ramfx-stills","title":"RAMFX / Stills","modules":["pilot_raw.so","pilot_burst.so","pilot_cardspeed.so","pilot_stills.so"]},
    {"id":"ramfx-video","title":"RAMFX / Video + Creative Look","modules":["pilot_opengate.so","hdos.so","pilot_looks.so"]},
    {"id":"hardware","title":"Hardware","modules":["pilot_fan.so","pilot_adc14.so"]},
    {"id":"diagnostics","title":"Diagnostics","modules":["pilot_fwverify.so"]}
  ]
}
JSON
cat > README.txt <<'TXT'
FX30 Pilot SD package (FX30 6.01)

Required loader files (keep at /pilot/):
  modules.json       Pilot loader manifest; do not rename on a real camera
  pilot_menu_ui.so   menu host; load this first

RAMFX-derived camera features:
  pilot_raw.so       RAW file type menu
  pilot_burst.so     continuous-drive speed menu
  pilot_cardspeed.so media-rate guard
  pilot_stills.so    stills/session controls
  pilot_opengate.so  Open Gate and recording menu
  hdos.so            HD oversampling
  pilot_looks.so     Creative Look menu

Other Pilot features:
  pilot_fan.so       fan policy
  pilot_adc14.so     sensor table diagnostics
  pilot_fwverify.so  firmware identity/guard

modules.meta.json is documentation for humans and tools; the camera ignores it.
Do not copy QEMU-only files (modules.jsn, menuui.so, observer payloads) to a real SD card.
TXT
sha256sum modules.json modules.meta.json README.txt "${files[@]}" > SHA256SUMS
sha256sum -c SHA256SUMS
echo "Pilot SD package complete: ${#files[@]} modules in $out"


