#!/usr/bin/env bash
# Build the complete FX30 Pilot SD package. Never mount or write a card.
# The output is flat because the camera loader resolves /pilot/*.so only.
set -euo pipefail
if [[ ${PILOT_LCDCAL_LIVE_LAB:-0} != 0 ]]; then
    echo 'LCD live trials require an isolated module build, not build-sync.sh' >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
: "${PILOT_SDK:?set PILOT_SDK to the frozen FX30 menu SDK (absolute path)}"
sdk=$(realpath "$PILOT_SDK")
export PILOT_SDK="$sdk"
if [[ ${PILOT_LOOK_TONE:-0} == 1 ]]; then
    export PILOT_TONE_DIR=$(realpath "${PILOT_TONE_DIR:-$root/local/modules/looks/dependencies/tone}")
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
out=${PILOT_SD_OUT:-local/device/sync/device}
mkdir -p "$out"
out=$(realpath "$out")
# One SDK for both the menu and module structs. Never edit the submodule.
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/modules"
cp -R modules/{common,burst,cardspeed,checks,fan,fwverify,looks,videomodel,playback,raw,pilot_canvas,monitor,grid,lcdcal,sigma_ui,menu_layout,precapture,usbssd,rawvideo} "$work/modules/"
mkdir -p "$work/modules/menu_ui"
cp modules/menu_ui/menu_cl_labels.inc "$work/modules/menu_ui/"
ln -s "$sdk" "$work/upstream"
cd "$work"
for retired in pilot_desqueeze.so pilot_shutter_angle.so pilot_cine_ei.so pilot_cineei.so pilot_usb_storage.so modules/pilot_usb_storage pilot_lvframe.so modules/pilot_lvframe pilot_opengate.so pilot_stills.so stills.so pilot_adc14.so adc14.so hdos.so pilot_oversample.so; do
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
# Package selection only. Explicit USBSSD selection wins over the old alias.
case ${PILOT_USB_STORAGE_LAB:-0} in
    0) ;;
    1) PILOT_USBSSD_LAB=${PILOT_USBSSD_LAB:-1} ;;
    *) echo 'PILOT_USB_STORAGE_LAB must be 0 or 1' >&2; exit 2 ;;
esac
if [[ ${PILOT_USBSSD_LAB:-0} == 0 && -e $out/modules/pilot_usbssd ]]; then
    echo 'Stale modules/pilot_usbssd; use a clean PILOT_SD_OUT' >&2; exit 1
fi
# Resolve dependencies once. The same ordered list drives the build, configs
# and documentation; V3 keeps About in Settings, outside the 16 module rows.
optional=()
canvas=${PILOT_CANVAS_LAB:-0}
case ${PILOT_LCDCAL_EMBED:-0} in
    0) ;;
    1) [[ ${PILOT_LCDCAL_LAB:-0} == 0 ]] || { echo 'Choose embedded or standalone LCDCal, not both' >&2; exit 2; }
       canvas=1 ;;
    *) echo 'PILOT_LCDCAL_EMBED must be 0 or 1' >&2; exit 2 ;;
esac
for feature in canvas monitor grid lcdcal sigma_ui precapture usbssd menu_layout rawvideo; do
    flag=PILOT_${feature^^}_LAB
    case ${!flag:-0} in
        0) ;;
        1) case $feature in monitor|grid|lcdcal|sigma_ui) canvas=1 ;; esac
           if [[ $feature != canvas ]]; then optional+=("$feature"); fi ;;
        *) echo "$flag must be 0 or 1" >&2; exit 2 ;;
    esac
    if [[ $feature != canvas && ${!flag:-0} == 0 && -e $out/pilot_$feature.so ]]; then
        echo "Stale pilot_$feature.so; use a clean PILOT_SD_OUT" >&2; exit 1
    fi
done
if [[ $canvas == 1 ]]; then
    optional=(canvas "${optional[@]}")
elif [[ -e $out/pilot_canvas.so ]]; then
    echo 'Stale Monitor/Canvas; use a clean PILOT_SD_OUT' >&2; exit 1
fi
for feature in "${optional[@]}"; do
    dir=$feature
    if [[ $feature == canvas ]]; then dir=pilot_canvas; fi
    specs+=("$feature:modules/$dir/build.sh:pilot_$feature.so")
done
if (( ${#specs[@]} > 16 )); then
    echo 'FX30 loader supports 16 modules; split these LAB features into separate packages' >&2; exit 2
fi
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
    readelf -h "$out/$file" | grep 'Machine:.*AArch64' >/dev/null
    if readelf -d "$out/$file" | grep TEXTREL >/dev/null ||
       readelf -V "$out/$file" | grep -oE 'GLIBC_[0-9.]+' | grep -vx 'GLIBC_2.17' >/dev/null; then
        echo "Unexpected ABI or text relocations: $file" >&2; exit 1
    fi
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
# The old status-only client has the same filename and model marker. Require
# the new command keys on both sides before writing the loader manifest.
if [[ ${PILOT_USBSSD_LAB:-0} == 1 ]]; then
    for file in pilot_usbssd.so pilot_menu_ui.so; do
        for key in 'USB SSD Record' 'USB SSD Slot' 'USB SSD Eject'; do
            grep -aFq -- "$key" "$file" || { echo "Incompatible $file: missing $key" >&2; exit 1; }
        done
    done
fi
if [[ ${PILOT_MONITOR_LAB:-0} == 1 ]]; then
    readelf -W --dyn-syms pilot_canvas.so | grep 'GLOBAL .* pilot_fx30_canvas_monitor_v1$' >/dev/null
    grep -aq 'pilot_fx30_canvas_monitor_v1' pilot_monitor.so
    if grep -aEq 'pilot_fx30_opd_(panel|tick)_v1' pilot_{canvas,monitor,menu_ui}.so; then
        echo 'Mixed legacy OPD and Canvas binaries' >&2; exit 1
    fi
fi
if [[ $canvas == 1 ]]; then
    symbols=$(readelf -W --dyn-syms pilot_canvas.so)
    for entry in shared_canvas_v1 shared_canvas_ext_v1 canvas_run_on_ui_v1 canvas_attach_v2 \
                 canvas_text_set_v1 canvas_commit_v1 canvas_overlay_set_rgba4444_v1; do
        grep -q "GLOBAL .* pilot_$entry\$" <<<"$symbols"
    done
fi
if [[ ${PILOT_LCDCAL_LAB:-0} == 1 || ${PILOT_LCDCAL_EMBED:-0} == 1 ]]; then
    grep -q 'GLOBAL .* pilot_fx30_canvas_rects_v1$' <<<"$symbols"
    lcd_owner=pilot_lcdcal.so
    if [[ ${PILOT_LCDCAL_EMBED:-0} == 1 ]]; then lcd_owner=pilot_canvas.so; fi
    grep -aq 'pilot_fx30_canvas_rects_v1' "$lcd_owner"
    grep -aq 'Reference Chart' "$lcd_owner"
fi
if [[ ${PILOT_GRID_LAB:-0} == 1 ]]; then
    readelf -W --dyn-syms pilot_grid.so | grep 'GLOBAL .* pilot_grid_view_v1$' >/dev/null
fi
if [[ ${PILOT_SIGMA_UI_LAB:-0} == 1 ]]; then
    readelf -W --dyn-syms pilot_menu_ui.so | grep 'GLOBAL .* pilot_fx30_menu_snapshot_v1$' >/dev/null
    readelf -W --dyn-syms pilot_sigma_ui.so | grep 'GLOBAL .* sigma_playback_v1$' >/dev/null
fi
for feature in "${optional[@]}"; do
    case $feature in
        canvas) config='{"title_en":"LCD Canvas","title_zh":"取景画布","description_en":"Shared LCD layers.","description_zh":"监看与构图共用的取景画布。"}' ;;
        monitor) config='{"title_en":"Monitoring Tools","title_zh":"监看工具","description_en":"OPD scopes; requires FX30 Canvas and MenuUI.","description_zh":"测光示波；需要配套 FX30 画布和菜单。"}' ;;
        rawvideo) config='{"title_en":"RAW Video (LAB)","title_zh":"RAW 视频（实验）","description_en":"12-bit DNG writer only; no camera RAW input.","description_zh":"仅支持 12 位 DNG 序列写入，尚无机身 RAW 源。"}' ;;
        precapture) config='{"title_en":"Pre-Capture","title_zh":"预拍摄","description_en":"Photo pre-capture only; video preroll is planned separately.","description_zh":"当前仅照片预拍；视频预录列入后续计划。"}' ;;
        usbssd) config='{"title_en":"USB SSD","title_zh":"USB SSD","description_en":"Record, slot and eject. Recording stays OFF without a USB host and media proxy.","description_zh":"外录开关、槽位和弹出。缺少 USB 主机或媒体代理时外录保持关闭。"}' ;;
        lcdcal) config='{"title_en":"LCDCal Preview","title_zh":"LCD 校色预览","description_en":"Canvas reference chart only. No panel writes.","description_zh":"仅预览参考色卡，不修改屏幕校色表。"}' ;;
        grid) config='{"title_en":"Composition","title_zh":"构图辅助","description_en":"Requires verified image viewport.","description_zh":"仅在已验证图像视口显示。"}' ;;
        menu_layout) config='{"title_en":"Menu Layout","title_zh":"菜单布局","description_en":"Read-only layout.json display order.","description_zh":"只读取布局文件，不修改模块加载顺序。"}' ;;
        sigma_ui) config='{"title_en":"SigmaUI","title_zh":"快捷菜单","description_en":"Experimental page host. Verified input required.","description_zh":"实验页面宿主；需验证输入。"}' ;;
    esac
    dir=modules/pilot_$feature
    mkdir -p "$dir"
    printf '%s\n' "$config" > "$dir/config.json"
    if [[ $feature == menu_layout ]]; then
        readelf -W --dyn-syms pilot_menu_layout.so | grep 'GLOBAL .* pilot_fx30_menu_layout_v1$' >/dev/null
        if [[ ! -e $dir/layout.json ]]; then
            install -m 0644 "$work/modules/menu_layout/layout.json" "$dir/layout.json"
        fi
        optional_configs+=("$dir/layout.json")
    fi
    optional_configs+=("$dir/config.json")
    optional_names+=("\"pilot_$feature.so\"")
done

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
  Optional pilot_canvas.so + pilot_monitor.so: OPD only; requires FX30 Canvas and MenuUI
  Optional pilot_lcdcal.so: Canvas reference chart and three presets. No panel writes.
  Optional pilot_grid.so + pilot_sigma_ui.so: LAB only; no unverified input or image viewport
  Optional pilot_precapture.so: photo and GOP rings; requires capture providers
  pilot_fwverify.so  firmware identity/guard

modules.meta.json is documentation for humans and tools; the camera ignores it.
Do not copy QEMU-only files (modules.jsn, menuui.so, observer payloads) to a real SD card.
TXT
if [[ ${PILOT_RAWVIDEO_LAB:-0} == 1 ]]; then
    echo 'RAW Video LAB: DNG12 sequence sink only. No camera RAW source or REC control.' >> README.txt
fi
if [[ ${PILOT_MENU_LAYOUT_LAB:-0} == 1 ]]; then
    echo 'Menu Layout: edit modules/pilot_menu_layout/layout.json, then Pilot Settings > Reload Layout. Never reorder modules.json.' >> README.txt
fi
if [[ ${PILOT_USBSSD_LAB:-0} == 1 ]]; then
    echo 'USB SSD: Record, Slot and Eject. Without an independent USB host and media proxy, Record stays OFF and shows the reason.' >> README.txt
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

