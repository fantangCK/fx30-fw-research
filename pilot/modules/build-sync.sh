#!/usr/bin/env bash
# Build the complete FX30 Pilot SD package. Never mount or write a card.
# The output is flat because the camera loader resolves /pilot/*.so only.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
: "${PILOT_SDK:?set PILOT_SDK to the frozen FX30 menu SDK (absolute path)}"
sdk=$(realpath "$PILOT_SDK")
export PILOT_SDK="$sdk"
if [[ ${PILOT_LOOK_TONE:-0} == 1 ]]; then
    export PILOT_TONE_DIR=$(realpath "${PILOT_TONE_DIR:-$root/local/tone}")
fi
cd "$root"
: "${PILOT_A6700_SYSROOT:?set PILOT_A6700_SYSROOT to the FX30 sysroot}"
export AARCH64_CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}" PILOT_MODEL=fx30 PILOT_MODEL_MACRO=PILOT_MODEL_FX30
export PILOT_SYSROOT="$PILOT_A6700_SYSROOT" PILOT_OG_QEMU_TEST=0 PILOT_HS_PROFILE_LAB=0
# Pass through only explicit, isolated OG entry trials.
export PILOT_OG_PROXY_TEST="${PILOT_OG_PROXY_TEST:-0}" PILOT_OG57_MOVIE_LAB="${PILOT_OG57_MOVIE_LAB:-0}"
case "$PILOT_OG_PROXY_TEST:$PILOT_OG57_MOVIE_LAB" in
  0:0|1:0|0:1) ;;
  *) echo 'Choose either 4K Proxy or 5.7K Movie, not both' >&2; exit 2;;
esac
out=${PILOT_SD_OUT:-local/sync/device}
mkdir -p "$out"
out=$(realpath "$out")
# One SDK for both the menu and module structs. Never edit the submodule.
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/modules"
cp -R modules/{common,burst,cardspeed,checks,fan,fwverify,looks,videomodel,playback,raw,monitor,precapture,usb_storage,usbssd} "$work/modules/"
mkdir -p "$work/modules/menu_ui"
cp modules/menu_ui/menu_cl_labels.inc "$work/modules/menu_ui/"
ln -s "$sdk" "$work/upstream"
cd "$work"
for retired in pilot_lvframe.so modules/pilot_lvframe pilot_opengate.so pilot_stills.so stills.so pilot_adc14.so adc14.so hdos.so pilot_oversample.so; do
    if [[ -e "$out/$retired" ]]; then
        echo "Retired module $retired in output; use a clean PILOT_SD_OUT directory" >&2
        exit 1
    fi
done

declare -a specs=(
  'menu_ui:tools/build-device-menu.sh:pilot_menu_ui.so'
  'checks:modules/checks/build.sh:pilot_checks.so'
  'videomodel:modules/videomodel/build.sh:pilot_videomodel.so'
  'playback:modules/playback/build.sh:pilot_playback.so'
  'looks:modules/looks/build.sh:pilot_looks.so'
  'fwverify:modules/fwverify/build.sh:pilot_fwverify.so'
  'raw:modules/raw/build.sh:pilot_raw.so'
  'burst:modules/burst/build.sh:pilot_burst.so'
  'fan:modules/fan/build.sh:pilot_fan.so'
  'cardspeed:modules/cardspeed/build.sh:pilot_cardspeed.so'
  )
for feature in monitor precapture usb_storage usbssd; do
    flag=PILOT_${feature^^}_LAB
    case ${!flag:-0} in
        0) ;;
        1) specs+=("$feature:modules/$feature/build.sh:pilot_$feature.so") ;;
        *) echo "$flag must be 0 or 1" >&2; exit 2 ;;
    esac
done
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
printf '%s\n' '{"title_en":"System Diagnostics","title_zh":"系统诊断","description_en":"Temperature, LCD table and SDB read-only checks; no display or network changes.","description_zh":"只读系统检查。"}' > modules/pilot_checks/config.json
printf '%s\n' '{"title_en":"Fan Control","title_zh":"风扇控制","description_en":"Still Fan On/Off. Sony settings unchanged.","description_zh":"静态拍摄风扇开关，不改原厂设置。"}' > modules/pilot_fan/config.json
printf '%s\n' '{"title_en":"Playback and Display","title_zh":"回放与显示","description_en":"Open Gate playback and 3:2 display.","description_zh":"OG回放与显示。"}' > modules/pilot_playback/config.json
mkdir -p modules/pilot_videomodel modules/pilot_raw modules/pilot_burst
if [[ ${PILOT_RAW_NATIVE_ONLY:-2} == 1 ]]; then
    printf '%s\n' '{"title_en":"RAW File Type","title_zh":"RAW文件类型","description_en":"Native RAW selection. ADC14 off.","description_zh":"原厂切换，ADC14联动关闭。"}' > modules/pilot_raw/config.json
elif [[ ${PILOT_RAW_NATIVE_ONLY:-2} == 3 ]]; then
    printf '%s\n' '{"title_en":"RAW File Type","title_zh":"RAW文件类型","description_en":"Native RAW; ADC14 write sync.","description_zh":"原厂切换；ADC14写入联动。"}' > modules/pilot_raw/config.json
else
    printf '%s\n' '{"title_en":"RAW File Type","title_zh":"RAW文件类型","description_en":"Native RAW; ADC14 monitoring only.","description_zh":"原厂切换，ADC14只读监测。"}' > modules/pilot_raw/config.json
fi
printf '%s\n' '{"title_en":"Continuous Shooting","title_zh":"连拍","description_en":"Sony burst speed menu.","description_zh":"连拍速度菜单。"}' > modules/pilot_burst/config.json
printf '%s\n' '{"title_en":"Video Settings","title_zh":"视频设置","description_en":"Open Gate, Oversampling and recording settings.","description_zh":"OG与超采设置。"}' > modules/pilot_videomodel/config.json
optional_configs=()
optional_names=()
if [[ ${PILOT_MONITOR_LAB:-0} == 1 ]]; then
    mkdir -p modules/pilot_monitor
    printf '%s\n' '{"title_en":"Monitoring Tools","title_zh":"监看工具","description_en":"OPD scopes; verified grid and presenter required.","description_zh":"测光示波；需要已验证的网格源与显示接口。"}' > modules/pilot_monitor/config.json
    optional_configs+=(modules/pilot_monitor/config.json)
    optional_names+=('"pilot_monitor.so"')
fi
if [[ ${PILOT_PRECAPTURE_LAB:-0} == 1 ]]; then
    mkdir -p modules/pilot_precapture
    printf '%s\n' '{"title_en":"Pre-Capture","title_zh":"预拍摄","description_en":"Bounded photo pre-capture ring; explicit frame producer required.","description_zh":"有界预拍摄缓存；需要明确的帧源接入。"}' > modules/pilot_precapture/config.json
    optional_configs+=(modules/pilot_precapture/config.json)
    optional_names+=('"pilot_precapture.so"')
fi

if [[ ${PILOT_USB_STORAGE_LAB:-0} == 1 ]]; then
    mkdir -p modules/pilot_usb_storage
    printf '%s\n' '{"title_en":"USB Storage","title_zh":"USB 存储","description_en":"Read-only USB host and disk checks.","description_zh":"只读检测 USB 主机与硬盘挂载状态。"}' > modules/pilot_usb_storage/config.json
    optional_configs+=(modules/pilot_usb_storage/config.json)
    optional_names+=('"pilot_usb_storage.so"')
fi

if [[ ${PILOT_USBSSD_LAB:-0} == 1 ]]; then
    mkdir -p modules/pilot_usbssd
    printf '%s\n' '{"title_en":"USB SSD","title_zh":"USB SSD","description_en":"USB role and disk diagnostics. Not a recording destination.","description_zh":"USB 角色和磁盘检测，非录像目标。"}' > modules/pilot_usbssd/config.json
    optional_configs+=(modules/pilot_usbssd/config.json)
    optional_names+=('"pilot_usbssd.so"')
fi

# Loader contract: array of enabled module filenames (framework validator format).
printf '{"modules":["%s"' "${files[0]}" > modules.json
printf ',"%s"' "${files[@]:1}" >> modules.json
printf ']}\n' >> modules.json
capture_names=$(IFS=,; echo "${optional_names[*]}")
cat > modules.meta.json <<JSON
{
  "format": 1,
  "device": "FX30-6.01",
  "groups": [
    {"id":"photo","title":"Photo and Media","modules":["pilot_raw.so","pilot_burst.so","pilot_cardspeed.so"]},
    {"id":"ramfx-video","title":"RAMFX / Video + Creative Look","modules":["pilot_playback.so","pilot_videomodel.so","pilot_looks.so"]},
    {"id":"hardware","title":"Hardware","modules":["pilot_fan.so"]},
    {"id":"diagnostics","title":"Diagnostics","modules":["pilot_checks.so","pilot_fwverify.so"]},
    {"id":"capture","title":"Monitoring and Capture","modules":[$capture_names]}
  ]
}
JSON
cat > README.txt <<'TXT'
FX30 Pilot SD package (FX30 6.01)

Required loader files (keep at /pilot/):
  modules.json       Pilot loader manifest; do not rename on a real camera
  pilot_menu_ui.so   menu host; load this first

RAMFX-derived camera features:
  pilot_raw.so       Native RAW selection
  pilot_burst.so     continuous-drive speed menu
  pilot_cardspeed.so media-rate guard
  pilot_playback.so  Playback and Display
  pilot_videomodel.so  Video: Open Gate, Oversampling and recording settings
  pilot_looks.so     Creative Look menu

Other Pilot features:
  pilot_fan.so       Still Fan On/Off (experimental)
  pilot_checks.so    read-only LCD and SDB checks
  Optional pilot_usb_storage.so: read-only root hub and disk detection
  Optional pilot_usbssd.so: USB role/disk diagnostics, no external recording
  Optional pilot_monitor.so: OPD only; grid and presenter required
  Optional pilot_precapture.so: photo ring; requires shutter and still adapter
  pilot_fwverify.so  firmware identity/guard

modules.meta.json is documentation for humans and tools; the camera ignores it.
Do not copy QEMU-only files (modules.jsn, menuui.so, observer payloads) to a real SD card.
TXT
if [[ ${PILOT_USBSSD_LAB:-0} == 1 && ${PILOT_USBSSD_HOST_LAB:-0} == 1 ]]; then
    echo 'LAB: USB Host preference and explicit role requests enabled; no automatic role changes.' >> README.txt
fi
if [[ ${PILOT_RAW_NATIVE_ONLY:-2} == 1 ]]; then
    echo 'RAW isolation build: original Sony selection, no ADC14 linkage or CP polling.' >> README.txt
elif [[ ${PILOT_RAW_NATIVE_ONLY:-2} == 3 ]]; then
    echo 'RAW write-sync build: ADC14 selector writes enabled for stable still-mode RAW state.' >> README.txt
else
    echo 'RAW monitor build: ADC14 selector is read-only.' >> README.txt
fi
if [[ ${PILOT_LOOK_TONE:-0} == 1 ]]; then
    echo 'Experimental LOOK_TONE 6.01: stop recording, check state before use; restore Stock before downgrade.' >> README.txt
fi
sha256sum modules.json modules.meta.json modules/pilot_checks/config.json modules/pilot_fan/config.json modules/pilot_playback/config.json modules/pilot_raw/config.json modules/pilot_burst/config.json modules/pilot_videomodel/config.json "${optional_configs[@]}" README.txt "${files[@]}" > SHA256SUMS
sha256sum -c SHA256SUMS
echo "Pilot SD package complete: ${#files[@]} modules in $out"

