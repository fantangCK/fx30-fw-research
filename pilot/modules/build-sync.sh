#!/usr/bin/env bash
# Build the complete FX30 Pilot SD package. Never mount or write a card.
# The output is flat because the camera loader resolves /pilot/*.so only.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
: "${PILOT_SDK:?set PILOT_SDK to the frozen FX30 menu SDK (absolute path)}"
sdk=$(realpath "$PILOT_SDK")
cd "$root"
: "${PILOT_A6700_SYSROOT:?set PILOT_A6700_SYSROOT to the FX30 sysroot}"
export AARCH64_CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}" PILOT_MODEL=fx30 PILOT_MODEL_MACRO=PILOT_MODEL_FX30
export PILOT_SYSROOT="$PILOT_A6700_SYSROOT" PILOT_OG_QEMU_TEST=0 PILOT_HS_PROFILE_LAB=0 PILOT_OG_PROXY_TEST=0
out=${PILOT_SD_OUT:-local/sync/device}
mkdir -p "$out"
out=$(realpath "$out")
# One SDK for both the menu and module structs. Never edit the submodule.
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/modules"
cp -R modules/{burst,cardspeed,checks,fan,fwverify,looks,opengate,playback,raw} modules/*.h modules/build-option.sh "$work/modules/"
ln -s "$sdk" "$work/upstream"
cd "$work"
for retired in pilot_stills.so stills.so pilot_adc14.so adc14.so hdos.so pilot_oversample.so; do
    if [[ -e "$out/$retired" ]]; then
        echo "Retired module $retired in output; use a clean PILOT_SD_OUT directory" >&2
        exit 1
    fi
done

declare -a specs=(
  'menu_ui:tools/build-device-menu.sh:pilot_menu_ui.so'
  'checks:modules/checks/build.sh:pilot_checks.so'
  'opengate:modules/opengate/build.sh:pilot_opengate.so'
  'playback:modules/playback/build.sh:pilot_playback.so'
  'looks:modules/looks/build.sh:pilot_looks.so'
  'raw:modules/raw/build.sh:pilot_raw.so'
  'fan:modules/fan/build.sh:pilot_fan.so'
  'burst:modules/burst/build.sh:pilot_burst.so'
  'cardspeed:modules/cardspeed/build.sh:pilot_cardspeed.so'
  'fwverify:modules/fwverify/build.sh:pilot_fwverify.so'
)
declare -a files=()
for spec in "${specs[@]}"; do
    IFS=: read -r _ script file <<<"$spec"
    if [[ $file == pilot_menu_ui.so ]]; then
        bash "$root/$script" "$sdk" "$out/$file"
    else
        bash "$script" "$out/$file"
    fi
    readelf --dyn-syms -W "$out/$file" | grep -E 'GLOBAL +DEFAULT +[0-9]+ +pilot_module_model_fx30$' >/dev/null || {
        echo "Missing FX30 model marker: $file" >&2; exit 1;
    }
    files+=("$file")
done

cd "$out"
mkdir -p modules/pilot_playback modules/pilot_fan modules/pilot_checks
printf '%s\n' '{"title_en":"System Diagnostics","title_zh":"系统诊断","description_en":"Temperature, LCD table and SDB read-only checks; no display or network changes.","description_zh":"温度、LCD表和SDB只读检查；不修改显示、不启动网络。"}' > modules/pilot_checks/config.json
printf '%s\n' '{"title_en":"Fan Control","title_zh":"风扇控制","description_en":"Adds Always Off to Sony Fan Control.","description_zh":"原厂风扇控制增加“始终关闭”。"}' > modules/pilot_fan/config.json
printf '%s\n' '{"title_en":"Playback and Display","title_zh":"回放与显示","description_en":"Open Gate playback and 3:2 display.","description_zh":"Open Gate回放与3:2显示。"}' > modules/pilot_playback/config.json
mkdir -p modules/pilot_opengate modules/pilot_raw modules/pilot_burst
printf '%s\n' '{"title_en":"RAW File Type","title_zh":"RAW文件类型","description_en":"Sony RAW menu with ADC14 linkage.","description_zh":"Sony RAW菜单与ADC14联动。"}' > modules/pilot_raw/config.json
printf '%s\n' '{"title_en":"Continuous Shooting","title_zh":"连拍","description_en":"Sony burst speed menu.","description_zh":"Sony连拍速度菜单。"}' > modules/pilot_burst/config.json
printf '%s\n' '{"title_en":"Video Settings","title_zh":"视频设置","description_en":"Open Gate, Oversampling and recording settings.","description_zh":"Open Gate、Oversampling和录制设置。"}' > modules/pilot_opengate/config.json

# Loader contract: array of enabled module filenames (framework validator format).
printf '{"modules":["%s"' "${files[0]}" > modules.json
printf ',"%s"' "${files[@]:1}" >> modules.json
printf ']}\n' >> modules.json
cat > modules.meta.json <<'JSON'
{
  "format": 1,
  "device": "FX30-6.01",
  "groups": [
    {"id":"photo","title":"Photo and Media","modules":["pilot_raw.so","pilot_burst.so","pilot_cardspeed.so"]},
    {"id":"ramfx-video","title":"RAMFX / Video + Creative Look","modules":["pilot_playback.so","pilot_opengate.so","pilot_looks.so"]},
    {"id":"hardware","title":"Hardware","modules":["pilot_fan.so"]},
    {"id":"diagnostics","title":"Diagnostics","modules":["pilot_checks.so","pilot_fwverify.so"]}
  ]
}
JSON
cat > README.txt <<'TXT'
FX30 Pilot SD package (FX30 6.01)

Required loader files (keep at /pilot/):
  modules.json       Pilot loader manifest; do not rename on a real camera
  pilot_menu_ui.so   menu host; load this first

RAMFX-derived camera features:
  pilot_raw.so       RAW file type menu with ADC14 linkage
  pilot_burst.so     continuous-drive speed menu
  pilot_cardspeed.so media-rate guard
  pilot_playback.so  Playback and Display
  pilot_opengate.so  Video: Open Gate, Oversampling and recording settings
  pilot_looks.so     Creative Look menu

Other Pilot features:
  pilot_fan.so       fan policy
  pilot_checks.so    read-only LCD and SDB checks
  pilot_fwverify.so  firmware identity/guard

modules.meta.json is documentation for humans and tools; the camera ignores it.
Do not copy QEMU-only files (modules.jsn, menuui.so, observer payloads) to a real SD card.
TXT
sha256sum modules.json modules.meta.json modules/pilot_checks/config.json modules/pilot_fan/config.json modules/pilot_playback/config.json modules/pilot_raw/config.json modules/pilot_burst/config.json modules/pilot_opengate/config.json README.txt "${files[@]}" > SHA256SUMS
sha256sum -c SHA256SUMS
echo "Pilot SD package complete: ${#files[@]} modules in $out"


