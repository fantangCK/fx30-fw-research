#!/usr/bin/env bash
# Simulate the real-device Pilot injection in QEMU using the EXACT artifacts
# planned for the camera: pristine stock appFw + the official pre-release
# pilot_fx30.so (sha256 9785c8de…) + the real sync/device module builds.
#
# The only adaptation is inside QEMU-only copies: the camera's FAT32 file
# layer in the emulator reads 8.3 short names, so "modules.json"/"config.json"
# filename strings are byte-overwritten to the .jsn short forms (same length,
# NUL padded). No code, offsets, or logic bytes are touched. Everything else —
# the DT_INIT boot hook patch, the framework binary, the module binaries — is
# byte-identical to what pilot_flash.py would install on the real camera.
#
# Usage: bash simulate-real-injection.sh [--menu-test] [--prepare-only] [--settle SECONDS]
set -euo pipefail

menu_test=0
here=$(cd "$(dirname "$0")" && pwd)
prepare_only=0
settle=45
while (($#)); do
    case "$1" in
        --menu-test) menu_test=1; shift ;;
        --prepare-only) prepare_only=1; shift ;;
        --settle) settle="$2"; shift 2 ;;
        *) echo "Usage: bash $0 [--menu-test] [--prepare-only] [--settle SECONDS]" >&2; exit 2 ;;
    esac
done

die() { echo "[FAIL] $*" >&2; exit 1; }
analysis=/root/fx30/fx30-qemu/runtime/analysis
source_root="$analysis/menu-root"
repo=/root/pilot-sim/repo
kit="$repo/qemu/kit"

[[ $EUID == 0 ]] || die "Run as root inside WSL Ubuntu."
[[ -f "$source_root/system/vmlinux.bin" && -f "$source_root/simulation/ui-card.fat" ]] ||
    die "The staged FX30 QEMU root or its test card is missing."
[[ -f "$analysis/ui-originals/appFw.so" ]] || die "Missing pristine appFw.so."
[[ -f "$kit/navdriver.py" ]] || die "Missing $kit/navdriver.py."

sha_check() { printf '%s  %s\n' "$1" "$2" | sha256sum --check --status || die "SHA-256 mismatch: $2"; }
stock_ap=72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883
pilot_ap=7bc8582f98c06554c2e8a84e59a60c61f4bd6501b03c099bc4355d34b02f6ce5
fw_release=9785c8de0d84a4d3787835ea924079d1d80857441d6d57f688f772dfeabcc92f

sha_check "$stock_ap" "$analysis/ui-originals/appFw.so"
sha_check "$fw_release" "$repo/pilot/local/device/flash/pilot_fx30.so"
echo "[OK] pristine appFw + pinned pre-release framework verified"

cd "$analysis"
run="$(mktemp -d "$analysis/menu-runs/pilot-real-$(date +%Y%m%d-%H%M%S)-XXXX")"
name="${run##*/}"
initrd="$analysis/$name.cpio"
scratch="$(mktemp -d "$analysis/.pilot-real-stage-XXXX")"
mnt="$(mktemp -d /tmp/fx30-real-card-XXXX)"
cleanup() {
    if mountpoint -q "$mnt"; then umount "$mnt" || true; fi
    rm -rf -- "$mnt" "$scratch"
}
trap cleanup EXIT

mkdir -p "$run/build"

# --- phase 1: QEMU filename adaptation of the real artifacts (byte-level, asserted) ---
ui="$repo/pilot/local/device/sync/device/pilot_menu_ui.so"
if (( menu_test )); then
    ui="$scratch/menu.so"
    PILOT_SYSROOT="$source_root" bash "$here/build-clean-menu.sh" /root/pilot-build/upstream "$ui"
fi
og="$repo/pilot/local/device/sync/device/pilot_videomodel.so"
if (( menu_test )); then og=${PILOT_MENU_OG_SO:-$og}; fi
raw="$repo/pilot/local/device/sync/device/pilot_raw.so"
if (( menu_test )); then raw=${PILOT_MENU_RAW_SO:-$raw}; fi
readelf -Ws "$raw" | grep -w pilot_adc14_probe >/dev/null || die "Rebuild RAW with integrated ADC14"
pb="$repo/pilot/local/device/sync/device/pilot_playback.so"
if (( menu_test )); then pb=${PILOT_MENU_PB_SO:-$pb}; fi
fan="$repo/pilot/local/device/sync/device/pilot_fan.so"
if (( menu_test )); then fan=${PILOT_MENU_FAN_SO:-$fan}; fi
checks="$repo/pilot/local/device/sync/device/pilot_checks.so"
if (( menu_test )); then checks=${PILOT_MENU_CHECKS_SO:-$checks}; fi
python3 - "$repo" "$run/build" "$ui" "$og" "$raw" "$pb" "$fan" "$checks" <<'PY'
import hashlib
import sys
from pathlib import Path

repo, out = Path(sys.argv[1]), Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)

def patch_strings(data, rules, label):
    data = bytearray(data)
    for old, new, expected in rules:
        if len(old) != len(new):
            raise SystemExit(f"{label}: length mismatch for {old!r}")
        count = bytes(data).count(old)
        if count != expected:
            raise SystemExit(f"{label}: {old!r} occurrence count {count} != expected {expected}")
        pos = 0
        for _ in range(count):
            idx = bytes(data).find(old, pos)
            data[idx:idx + len(old)] = new
            pos = idx + len(new)
    return bytes(data)

def jsn_form(long_bytes):
    # byte-wise: "X…json\0" -> "X…jsn\0\0", same total length so no offsets shift.
    assert long_bytes.endswith(b"json\x00")
    body = long_bytes[:-5] + b"jsn\x00"
    return body + b"\x00" * (len(long_bytes) - len(body))

# framework: only the path template is functional; log strings keep their text.
fw = (repo / "pilot/local/device/flash/pilot_fx30.so").read_bytes()
rule_fw = [(b"%c:/pilot/modules.json\x00", jsn_form(b"%c:/pilot/modules.json\x00"), 1)]
fw_q = patch_strings(fw, rule_fw, "framework")
if fw_q.find(b"%c:/pilot/modules.jsn\x00") < 0:
    raise SystemExit("framework: patched path template missing")
for marker in (b"pilot_fx30_v1_marker", b"pilot_fx30_v1_on_mount", b"pilot_fx30_get_api"):
    assert marker in fw_q, marker
(out / "pilot_fx30.so").write_bytes(fw_q)
print("framework adapted: manifest path->modules.jsn, sha256=%s" % hashlib.sha256(fw_q).hexdigest())

# menu_ui: manifest path x1, config.json path tails x2, self-name x2 -> menuui.so
mu = Path(sys.argv[3]).read_bytes()
name_old = b"pilot_menu_ui.so\x00"
name_new = b"menuui.so\x00" + b"\x00" * (len(name_old) - len(b"menuui.so\x00"))
rules_mu = [
    (b"%c:/pilot/modules.json\x00", jsn_form(b"%c:/pilot/modules.json\x00"), 1),
    (b"config.json\x00", jsn_form(b"config.json\x00"), 2),
    (name_old, name_new, 2),
]
mu_q = patch_strings(mu, rules_mu, "menu_ui")
(out / "MENUUI.SO").write_bytes(mu_q)
print("menu_ui adapted: jsn names + registration aligned, sha256=%s" % hashlib.sha256(mu_q).hexdigest())

# other modules: must be free of long-filename strings; copied byte-identical
manifest = []
for mod, short_name in [
    ("pilot_playback.so", "PLAYBACK.SO"),
    ("pilot_fan.so", "FAN.SO"),
    ("pilot_raw.so", "RAW.SO"),
    ("pilot_burst.so", "BURST.SO"),
    ("pilot_cardspeed.so", "CSPD.SO"),
    ("pilot_videomodel.so", "OPENGATE.SO"),
    ("pilot_looks.so", "LOOKS.SO"),
    ("pilot_checks.so", "CHECKS.SO"),
    ("pilot_fwverify.so", "FWVERIFY.SO"),
]:
    source = Path(sys.argv[4]) if mod == "pilot_videomodel.so" else repo / "pilot/local/device/sync/device" / mod
    if mod == "pilot_playback.so": source = Path(sys.argv[6])
    if mod == "pilot_checks.so": source = Path(sys.argv[8])
    if mod == "pilot_fan.so": source = Path(sys.argv[7])
    if mod == "pilot_raw.so": source = Path(sys.argv[5])
    data = source.read_bytes()
    for bad in (b"modules.json\x00", b"config.json\x00"):
        if bad in data:
            raise SystemExit(f"{mod}: unexpected long filename string present")
    (out / short_name).write_bytes(data)
    manifest.append((mod, short_name, hashlib.sha256(data).hexdigest()))
print("other modules byte-identical (no filename strings inside)")
PY

# --- phase 2: exact injection — pristine appFw + the real DT_INIT hook patch ---
python3 "$repo/pilot/modules/qemu/patch-appfw-pilot.py" \
    "$analysis/ui-originals/appFw.so" "$run/build/appFw.pilot.so" \
    --audit "$run/build/pilot-patch-audit.json" >/dev/null
sha_check "$pilot_ap" "$run/build/appFw.pilot.so"
echo "[OK] appFw patched: output matches the exact real-camera target sha256"

# --- phase 3: stage rootfs copy ---
cp -a --reflink=auto -- "$source_root" "$scratch/root"
root="$scratch/root"
install -m 0555 "$run/build/appFw.pilot.so" "$root/usr/lib/appFw.so"
install -m 0555 "$run/build/pilot_fx30.so" "$root/usr/lib/pilot_fx30.so"
echo "[OK] rootfs staged: patched appFw + pre-release framework at /usr/lib/pilot_fx30.so"

# --- phase 4: pilot card with 8.3 names ---
card="$root/simulation/ui-card.fat"
mount -o loop "$card" "$mnt"
rm -rf "$mnt/PILOT" 2>/dev/null || true
mkdir -p "$mnt/PILOT"
install -m 0555 "$run/build/MENUUI.SO"    "$mnt/PILOT/MENUUI.SO"
install -m 0555 "$run/build/RAW.SO"       "$mnt/PILOT/RAW.SO"
install -m 0555 "$run/build/BURST.SO"     "$mnt/PILOT/BURST.SO"
install -m 0555 "$run/build/CSPD.SO" "$mnt/PILOT/CSPD.SO"
install -m 0555 "$run/build/OPENGATE.SO"  "$mnt/PILOT/OPENGATE.SO"
install -m 0555 "$run/build/LOOKS.SO"     "$mnt/PILOT/LOOKS.SO"
install -m 0555 "$run/build/FWVERIFY.SO"  "$mnt/PILOT/FWVERIFY.SO"
install -m 0555 "$run/build/PLAYBACK.SO" "$mnt/PILOT/PLAYBACK.SO"
install -m 0555 "$run/build/FAN.SO" "$mnt/PILOT/FAN.SO"
mkdir -p "$mnt/PILOT/MODULES/FAN.SO"
printf '%s\n' '{"title":"Fan Control","description":"Sony Fan Control policies; Still mode only. Restore Auto before disabling."}' > "$mnt/PILOT/MODULES/FAN.SO/CONFIG.JSN"
install -m 0555 "$run/build/CHECKS.SO" "$mnt/PILOT/CHECKS.SO"
modules=(menuui checks opengate playback looks raw fan burst cspd fwverify)
python3 - "${modules[@]}" > "$mnt/PILOT/MODULES.JSN" <<'PY'
import json, sys
print(json.dumps({'modules':[m+'.so' for m in sys.argv[1:]]}, separators=(',',':')))
PY
sync
for mod in "${modules[@]}"; do
    f="${mod^^}.SO"
    cmp -s "$run/build/$f" "$mnt/PILOT/$f" || die "card readback mismatch: $f"
done
umount "$mnt"
echo "[OK] card staged: ${#modules[@]} manifest entries, readback verified"

# --- phase 5: pack initrd ---
( cd -- "$root"; find . -path ./pilot -prune -o -print0 | cpio --null -o -H newc --quiet ) > "$scratch/ui.cpio"
[[ "$(head -c 6 "$scratch/ui.cpio")" == 070701 ]] || die "Expected plain newc initrd."
mv -n -- "$scratch/ui.cpio" "$initrd"
echo "Initrd: $initrd"
echo "Run:    $run"

(( prepare_only )) && exit 0

# --- phase 6: boot ---
echo 'ENTER,DELETE,MENU,UP' > /root/bootseq.txt
env -u FX30_WEB_PORT FX30_WEB_PORT=8765 FX30_MENU_SWIPE=1 FX30_WEB_PILOT=1 \
    FX30_NAV_INITRD="$initrd" FX30_NAV_BOOTSEQ=/root/bootseq.txt \
    setsid nohup python3 -u "$kit/navdriver.py" "$run" --seconds "$settle" \
    > "$run/navdriver.log" 2>&1 < /dev/null &

echo "Navigator: $run/navdriver.log"
echo "Console:   $run/console.log"
echo "Web:       http://127.0.0.1:8765/"
echo "RUN_DIR=$run"
