#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
python3 -B ../../tools/check_local_layout.py --strict
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=c11 -Wall -Wextra -Werror ../experimental/{test_features,features}.c -o "$tmp/features"
"$tmp/features"
flags=(-std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -I../../upstream/patch -I../../upstream/modules/menu_ui)
for name in opd_scope canvas_fx30 canvas_input menu_layout grid grid_module lcdcal lcdcal_source lcdcal_output lcdcal_recovery lcdcal_module sigma_pages usbssd usb_port_trace usb_lan_session monitor monitor_live menu_opd monitor_canvas precapture photo still_capacity still_raw still_native still_owner still_shift still_input still_event movie_input rawvideo raw raw_selectors raw_syncwrite looks recording og_cp video_menu guard57 checks lv_temp fan probes; do
    cc "${flags[@]}" "test_$name.c" -rdynamic -pthread -ldl -lm -o "$tmp/$name"
    "$tmp/$name"
done
cc "${flags[@]}" -DPILOT_LCDCAL_LIVE_LAB=1 test_lcdcal_source.c -rdynamic -pthread -ldl -lm -o "$tmp/lcd-live"
"$tmp/lcd-live"
if [[ ${PILOT_TEST_JPEG:-0} == 1 ]]; then python3 test_photo_interop.py "$tmp/photo"; fi
cc "${flags[@]}" -shared -fPIC -fvisibility=hidden ../lcdcal/pilot_lcdcal.c -ldl -lm -o "$tmp/lcdcal.so"
cc "${flags[@]}" test_lcdcal_canvas.c -rdynamic -pthread -ldl -lm -o "$tmp/lcdcal-canvas"
"$tmp/lcdcal-canvas" "$tmp/lcdcal.so"
cc "${flags[@]}" -DPILOT_LCDCAL_EMBED=1 test_lcdcal_canvas.c ../lcdcal/pilot_lcdcal.c -rdynamic -pthread -ldl -lm -o "$tmp/lcdcal-embedded"
"$tmp/lcdcal-embedded"
cc "${flags[@]}" -DTEST_NO_PANEL test_monitor.c -rdynamic -pthread -ldl -o "$tmp/no-panel"
"$tmp/no-panel"
for name in usbssd_daemon usbssd_exfat usbssd_port_cache; do
    cc "${flags[@]}" "test_$name.c" -o "$tmp/$name"
    "$tmp/$name"
done
# Offline observations and FX30 volume fixtures, no camera or SDB credentials.
for name in local_paths local_snapshot usb_role_probe usb_fsys_volume usb_host_timeline cp_rec_probe photo_read_sdb photo_ap_static lcd_read_sdb; do
    (cd ../../tools && python3 -B -m unittest "tests.test_$name")
done
cc "${flags[@]}" -shared -fPIC -fvisibility=hidden ../monitor/pilot_monitor.c -pthread -ldl -o "$tmp/monitor.so"
cc "${flags[@]}" -shared -fPIC -fvisibility=hidden ../pilot_canvas/pilot_canvas.c -pthread -ldl -o "$tmp/canvas.so"
cc "${flags[@]}" test_canvas_client.c -rdynamic -ldl -o "$tmp/client"
"$tmp/client" "$tmp/canvas.so"
nm -D "$tmp/canvas.so" > "$tmp/canvas-symbols"
for entry in fx30_canvas_monitor_v1 canvas_attach_v2 canvas_is_active_v1 canvas_run_on_ui_v1 shared_canvas_v1 shared_canvas_ext_v1; do
    grep -q " T pilot_${entry}$" "$tmp/canvas-symbols"
done
if grep -aEq 'pilot_fx30_opd_(tick|panel)_v1' "$tmp/monitor.so" "$tmp/canvas.so"; then exit 1; fi
nm -D "$tmp/monitor.so" > "$tmp/symbols"
if grep -E 'pilot_lv_|pilot_monitor_(frame_|submit_rgb|render_v1|bind_v1)' "$tmp/symbols"; then exit 1; fi
for entry in bind_opd opd_source submit_opd; do grep -q " T pilot_monitor_${entry}_v1$" "$tmp/symbols"; done
for order in 0 1; do
    cc -std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -DPILOT_OG4_ORDER_LAB=$order \
       -I../../upstream/patch -I../../upstream/modules/menu_ui test_og4_av.c -rdynamic -pthread -ldl -o "$tmp/og4_av"
    "$tmp/og4_av"
done
# Compile the official fixture against its matching menu implementation unchanged.
ui=../../upstream/modules/menu_ui
cc -std=c11 -O2 -DPILOT_MODEL_FX30 -I"$ui/tests" -I"$ui" -I../../upstream/patch -I../../upstream/sdk "$ui/tests/test_navigation.c" -rdynamic -pthread -ldl -o "$tmp/navigation"
"$tmp/navigation"
if [[ $# -gt 0 ]]; then
    python3 ../videomodel/gen_record_banks.py "$1" > "$tmp/record_banks.h"
    diff -u --strip-trailing-cr ../videomodel/record_banks.h "$tmp/record_banks.h"
    echo 'OK: stock FX30 6.01 descriptor tables'
fi
