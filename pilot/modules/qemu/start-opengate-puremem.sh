#!/usr/bin/env bash
# Prepare and optionally boot an isolated QEMU Pilot/Open Gate pure-memory test.
# The stock menu-root is copied first; this script never modifies the default boot tree.
set -euo pipefail

usage() {
    echo "Usage: bash $0 [--prepare-only] [--settle SECONDS] [--no-web] [--port PORT]"
}

prepare_only=0
settle=20
web_port=8765
while (($#)); do
    case "$1" in
        --help|-h) usage; exit 0 ;;
        --web) web_port="${web_port:-8765}"; shift ;;
        --no-web) web_port=; shift ;;
        --port)
            [[ $# -ge 2 && "$2" =~ ^[0-9]{1,5}$ ]] &&
                (( 10#$2 >= 1 && 10#$2 <= 65535 )) || { usage >&2; exit 2; }
            web_port=$((10#$2)); shift 2 ;;
        --prepare-only) prepare_only=1; shift ;;
        --settle)
            [[ $# -ge 2 && "$2" =~ ^([0-9]|[1-5][0-9]|60)$ ]] || { usage >&2; exit 2; }
            settle="$2"; shift 2 ;;
        *) usage >&2; exit 2 ;;
    esac
done

die() { echo "[FAIL] $*" >&2; exit 1; }
analysis=/root/fx30/fx30-qemu/runtime/analysis
source_root="$analysis/menu-root"
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
module="${FX30_PILOT_OG_MODULE:-$repo/pilot/modules/opengate/build/pilot_opengate_qemu.so}"

[[ $EUID == 0 ]] || die "Run as root inside WSL Ubuntu."
[[ "$(stat -f -c %T "$analysis")" == ext2/ext3 ]] || die "The QEMU workspace must be on WSL ext4."
[[ -f "$source_root/system/vmlinux.bin" && -f "$source_root/simulation/ui-card.fat" ]] ||
    die "The staged FX30 QEMU root or its test card is missing."
[[ -f "$analysis/ui-originals/appFw.so" ]] || die "Missing pristine appFw.so."
[[ -f "$module" ]] || die "Missing QEMU opengate module: $module"
kit="$repo/qemu/kit"
[[ -f "$kit/navdriver.py" ]] || die "Missing $kit/navdriver.py."

if (( ! prepare_only )); then
    exec 9>/tmp/fx30-pilot-og.lock
    flock -n 9 || die "A Pilot OG launcher is already active."
    if pgrep -x qemu-system-aar >/dev/null ||
       pgrep -f '(^|/)python3? ([^ ]*/)?navdriver[.]py ' >/dev/null; then
        die "QEMU or navdriver is still running. Restart WSL before a new experiment."
    fi
fi

sha_check() { printf '%s  %s\n' "$1" "$2" | sha256sum --check --status || die "SHA-256 mismatch: $2"; }
stock_ap=72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883
pilot_ap=7bc8582f98c06554c2e8a84e59a60c61f4bd6501b03c099bc4355d34b02f6ce5
sha_check "$stock_ap" "$analysis/ui-originals/appFw.so"

cd "$analysis"
run="$(mktemp -d "$analysis/menu-runs/pilot-og-$(date +%Y%m%d-%H%M%S)-XXXX")"
name="${run##*/}"
initrd="$analysis/$name.cpio"
scratch="$(mktemp -d "$analysis/.pilot-og-stage-XXXX")"
mnt="$(mktemp -d /tmp/fx30-og-card-XXXX)"
cleanup() {
    if mountpoint -q "$mnt"; then umount "$mnt" || true; fi
    rm -rf -- "$mnt" "$scratch"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

mkdir -p "$run/build"
echo "Preparing $run"
bash "$repo/pilot/modules/qemu/build-sd-modules.sh" "$source_root" "$run/build"
PILOT_A6700_SYSROOT="$source_root" PILOT_STILLS_QEMU=1 bash "$repo/pilot/modules/stills/build.sh" "$run/build/stills.so"
PILOT_A6700_SYSROOT="$source_root" bash "$repo/pilot/modules/raw/build.sh" "$run/build/raw.so"
PILOT_A6700_SYSROOT="$source_root" bash "$repo/pilot/modules/burst/build.sh" "$run/build/burst.so"
PILOT_A6700_SYSROOT="$source_root" bash "$repo/pilot/modules/fwverify/build.sh" "$run/build/fwverify.so"
python3 "$repo/pilot/modules/qemu/patch-appfw-pilot.py" \
    "$analysis/ui-originals/appFw.so" "$run/build/appFw.pilot.so" \
    --audit "$run/build/pilot-patch-audit.json" >/dev/null
sha_check "$pilot_ap" "$run/build/appFw.pilot.so"

cp -a --reflink=auto -- "$source_root" "$scratch/root"
root="$scratch/root"
bash "$repo/pilot/modules/qemu/build-pilot-observer.sh" "$analysis/../.." "$root/simulation/menu-observe.so"
install -m 0555 "$run/build/appFw.pilot.so" "$root/usr/lib/appFw.so"
install -m 0555 "$run/build/pilot_fx30.so" "$root/usr/lib/pilot_fx30.so"

python3 - "$root/simulation/session.sh" <<'PY'
import sys
from pathlib import Path

path = Path(sys.argv[1])
text = path.read_text()
marker = 'export LD_PRELOAD="/simulation/menu-observe.so /simulation/file-media-config.so"'
if text.count(marker) != 1:
    raise SystemExit("Expected one standard menu observer preload")
text = text.replace("export FX30_NATIVE_STILL=1\n", "")
if "PILOT_OG_QEMU_TEST" not in text:
    text = text.replace(marker, "export PILOT_OG_QEMU_TEST=1\n" + marker, 1)
path.write_text(text)
PY

card="$root/simulation/ui-card.fat"
mount -o loop "$card" "$mnt"
mkdir -p "$mnt/PILOT"
install -m 0555 "$run/build/pilot_menu_ui_fx30.so" "$mnt/PILOT/MENUUI.SO"
install -m 0555 "$module" "$mnt/PILOT/OPENGATE.SO"
install -m 0555 "$run/build/stills.so" "$mnt/PILOT/STILLS.SO"
install -m 0555 "$run/build/raw.so" "$mnt/PILOT/RAW.SO"
install -m 0555 "$run/build/burst.so" "$mnt/PILOT/BURST.SO"
install -m 0555 "$run/build/fwverify.so" "$mnt/PILOT/FWVERIFY.SO"
printf '%s\n' '{"modules":["menuui.so","opengate.so","stills.so","raw.so","burst.so","fwverify.so"]}' > "$mnt/PILOT/MODULES.JSN"
sync
module_sha="$(sha256sum "$module" | awk '{print $1}')"
card_sha="$(sha256sum "$mnt/PILOT/OPENGATE.SO" | awk '{print $1}')"
[[ "$module_sha" == "$card_sha" ]] || die "OPENGATE.SO copy verification failed."
umount "$mnt"

( cd -- "$root"; find . -path ./pilot -prune -o -print0 | cpio --null -o -H newc --quiet ) > "$scratch/ui.cpio"
[[ "$(head -c 6 "$scratch/ui.cpio")" == 070701 ]] || die "Expected plain newc initrd."
mv -n -- "$scratch/ui.cpio" "$initrd"
[[ ! -e "$scratch/ui.cpio" ]] || die "Initrd path already exists: $initrd"

echo "Initrd: $initrd"
echo "Run:    $run"
echo "Module: $module"
sha256sum "$module"
(( prepare_only )) && exit 0

nav_env=(FX30_MENU_SWIPE=0)
if [[ -n "$web_port" ]]; then
    nav_env=(FX30_WEB_PORT="$web_port" FX30_MENU_SWIPE=1 FX30_WEB_PILOT=1)
fi
env -u FX30_WEB_PORT -u FX30_RAMFX_MENU_SWIPE "${nav_env[@]}" \
    FX30_NAV_INITRD="$initrd" FX30_NAV_BOOTSEQ=/nonexistent-no-bootseq-default \
    setsid nohup python3 -u "$kit/navdriver.py" "$run" --seconds "$settle" \
    > "$run/navdriver.log" 2>&1 < /dev/null &

echo "Navigator: $run/navdriver.log"
echo "Console:   $run/console.log"
if [[ -n "$web_port" ]]; then
    echo "Web console: http://127.0.0.1:$web_port/"
fi
echo "No bootseq is installed. Complete first-run setup with the browser controls or:"
echo "  python3 '$kit/keypad.py'"
echo "After the shooting screen is up, pure-memory controls can be triggered with SHX files:"
echo "  /tmp/pilot-og-apply, /tmp/pilot-og-apply-full, /tmp/pilot-og-violate-{fps,rec25,rec24,proxy,fmt}, /tmp/pilot-og-stock"
