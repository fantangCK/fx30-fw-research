#!/usr/bin/env bash
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
profile=-stock
if (( $# )); then
    case "$1" in
        -h|--help) profile="$1"; shift ;;
        --*) profile=-stock ;;
        *) profile="$1"; shift ;;
    esac
fi

case "$profile" in
    -ramfx|native)
        if (( $# == 0 )); then
            args=(--restore-menu --web)
        else
            args=(--native-menu --first-setup-english)
        fi ;;
    manual) args=(--native-menu --first-setup-english) ;;
    movie) args=(--native-menu --first-setup-english) ;;
    -still) args=(--stock-control --first-setup-english --still-mode) ;;
    -stock|stock) args=(--stock-control --first-setup-english --web) ;;
    raw) args=(--no-bootseq) ;;
    cp-probe) args=(--cp-probe --no-bootseq) ;;
    -pilot)
        if (( $# != 1 )); then
            echo "Usage: bash qemu/start.sh -pilot /path/to/prepared-pilot.cpio" >&2
            exit 2
        fi
        exec bash "$here/../ramfx/start.sh" --pilot-initrd "$1" --no-bootseq ;;
    -h|--help)
        echo "Usage: bash qemu/start.sh [-stock|-ramfx|-still|movie|raw|cp-probe] [--web] [--port PORT] [RAMFX options]"
        echo "       bash qemu/start.sh -pilot /path/to/prepared-pilot.cpio"
        echo "Default: stock firmware mode, no RAMFX/Pilot; cold boots replay the English first-run wizard. The browser console is enabled by default."
        exit 0 ;;
    *) echo "Unknown QEMU profile: $profile (see --help)" >&2; exit 2 ;;
esac

exec bash "$here/../ramfx/start.sh" "${args[@]}" "$@"
