#!/bin/bash
# Start the FX30 guest and serve its LCD on the local browser console.
set -euo pipefail

port=8765
settle=60
power_save_off=0
open_browser=0
while (( $# )); do
    case "$1" in
        --port|--settle)
            if [[ ! "${2:-}" =~ ^[0-9]{1,5}$ ]]; then
                echo "$1 requires a number" >&2
                exit 2
            fi
            if [[ "$1" == --port ]]; then port=$((10#$2)); else settle=$((10#$2)); fi
            shift 2 ;;
        --power-save-off) power_save_off=1; shift ;;
        --open-browser) open_browser=1; shift ;;
        -h|--help)
            echo "Usage: fx30-web.sh [--port PORT] [--settle SECONDS] [--power-save-off] [--open-browser]"
            exit 0 ;;
        *) echo "Unknown argument $1" >&2; exit 2 ;;
    esac
done
if (( port < 1 || port > 65535 )); then
    echo "--port must be 1..65535" >&2
    exit 2
fi

cd /root/fx30/fx30-qemu/runtime/analysis || {
    echo "Install the FX30 QEMU kit first. See docs/qemu.md." >&2
    exit 1
}
for required in navdriver.py astra_web_ui.html ui.cpio; do
    if [[ ! -s "$required" ]]; then
        echo "Missing $PWD/$required. Install the kit and stage the FX30 firmware." >&2
        exit 1
    fi
done
qemu=../sources/qemu-11.1.2/build-sony-ui/qemu-system-aarch64
if [[ ! -x "$qemu" ]]; then
    echo "Build the Sony QEMU binary at $PWD/$qemu. See docs/qemu.md." >&2
    exit 1
fi

exec 9>/tmp/fx30-web.lock
if ! flock -n 9 || pgrep -x qemu-system-aar >/dev/null || pgrep -f '[n]avdriver.py' >/dev/null; then
    echo "A QEMU session or FX30 navigator is already running." >&2
    exit 1
fi

mkdir -p menu-runs
run=$(mktemp -d "menu-runs/web-$(date +%Y%m%d-%H%M%S)-XXXX")
bootseq='UP,ENTER,SHUTTER_HALF'
if (( power_save_off )); then
    # Positional sequence from chocotan/fx30-qemu PR #2.
    bootseq+=',MENU,UP'
    for (( i=0; i<21; i++ )); do bootseq+=',DOWN'; done
    bootseq+=',ENTER,UP,UP,ENTER,UP,ENTER'
fi
printf '%s\n' "$bootseq" > "$run/bootseq.txt"

export FX30_NAV_BOOTSEQ="$run/bootseq.txt"
export FX30_WEB_PORT="$port" FX30_WEB_OPEN="$open_browser"
printf 'Run directory %s/%s\n' "$PWD" "$run"
exec python3 navdriver.py "$run" --seconds "$settle"
