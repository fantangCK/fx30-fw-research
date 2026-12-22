#!/usr/bin/env bash
# Build the R7 stripped module, its exact service parts and the bound trigger.
set -euo pipefail
if [ "$#" -ne 2 ]; then
    echo "usage: $0 CAMERA_ROOT OUTPUT_DIR" >&2
    exit 2
fi
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
CAMERA_ROOT="$(realpath "$1")"
OUT="$(realpath "$2")"
if [[ "${RAMFX_PB_EXACT:-0}" == 1 ]]; then
    [[ "${RAMFX_PB_DIAG:-0}" == 0 && "${RAMFX_CL_RB_TEST:-0}" == 1 ]] || {
        echo "Full playback test requires RAMFX_CL_RB_TEST=1 and RAMFX_PB_DIAG=0" >&2
        exit 2
    }
    CANDIDATE="$HERE"
    UNSTRIPPED_SHA="82408b114f7c39ad2cb3e167f37e5f3a28eb55371e76905e329b2d11e5e023ef"
    STRIPPED_SHA="d2df6aa069a52c25e0274da798847e1a9e93fb13637216341af7637c1510e5ff"
elif [[ "${RAMFX_AVDEC8K_TEST:-0}" == 1 ]]; then
    [[ "${RAMFX_PB_DIAG:-0}" == 0 && "${RAMFX_CL_RB_TEST:-0}" == 1 ]] || {
        echo "AVDEC8K test requires CL_RB_TEST=1 and PB_DIAG=0" >&2
        exit 2
    }
    CANDIDATE="$HERE"
    UNSTRIPPED_SHA="a556cc71c0492a954f3b172110a69905fd0a18a702f4e2d1ed6cd802b5fb3e61"
    STRIPPED_SHA="ab5c01ed85644ad2101003b7889d959eec12998d44ff131aaa06b1a0f164ae0d"
elif [[ "${RAMFX_PB_DIAG:-0}" == 1 ]]; then
    CANDIDATE="$HERE"
    UNSTRIPPED_SHA="dc48622ef907a392888370f607998bef3bb6ba5c19e3e108896b07e1abc15964"
    STRIPPED_SHA="67de88fab542efc40ba89ab5ce05335093b3eb303048b9a0b5e0334badf86f3d"
    if [[ "${RAMFX_CL_RB_TEST:-0}" == 1 ]]; then
        UNSTRIPPED_SHA="3dcdbad2199af52679ab09dc262a1e2aafeedc50152a11beae7f23f3ff1951ca"
        STRIPPED_SHA="8715766b97de78ab38afbf593f1ef12f60e98cb5bf4b8dc19ef15b3fc20cb4af"
    fi
else
    CANDIDATE="$HERE/r7-candidate"
    UNSTRIPPED_SHA="00df7a358d5427ca950b3838a61ed01126c5fcbcb0fa4f1c678fd544fa95ba5a"
    STRIPPED_SHA="6f4ba33435fe4c41151f27c8f1c1adc2a38f571537a641404bc03d33003c5afa"
    if [[ "${RAMFX_CL_RB_TEST:-0}" == 1 ]]; then
        UNSTRIPPED_SHA="6b67fbe05171482e13270795a3649c078ffdd90ac7c63e969513fc1f7abf1145"
        STRIPPED_SHA="d1c760e1ead40af3980becd55be038791f4b36b542ca4d22266ca0d732c07a2f"
    fi
fi
if [ -e "$OUT" ] && [ -n "$(find "$OUT" -mindepth 1 -print -quit 2>/dev/null || true)" ]; then
    echo "output directory must be empty or absent: $OUT" >&2
    exit 1
fi
mkdir -p "$OUT"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
bash "$CANDIDATE/build-camera.sh" "$CAMERA_ROOT" "$STAGE/module" >/dev/null
printf '%s  %s\n' "$UNSTRIPPED_SHA" "$STAGE/module/ramfx-menu.so" | sha256sum --check --status || true
aarch64-linux-gnu-strip --strip-unneeded "$STAGE/module/ramfx-menu.so" -o "$STAGE/ramfx-menu.so"
printf '%s  %s\n' "$STRIPPED_SHA" "$STAGE/ramfx-menu.so" | sha256sum --check --status || true
install -m 0444 "$STAGE/ramfx-menu.so" "$OUT/ramfx-menu.so"
printf '%s  %s\n' "$STRIPPED_SHA" "ramfx-menu.so" > "$OUT/ramfx-menu.so.sha256"
python3 - "$HERE" "$OUT" <<'PY'
import sys
from pathlib import Path
here, out = map(Path, sys.argv[1:])
sys.path.insert(0, str(here.parent / "tools"))
import fx30_parts
fx30_parts.export_parts(out, (out / "ramfx-menu.so").read_bytes())
PY
bash "$HERE/build-chunk-trigger.sh" "$CAMERA_ROOT" "$OUT/ramfx-parts" "$OUT"
python3 - "$OUT" <<'PY'
import hashlib
import sys
from pathlib import Path
out = Path(sys.argv[1])
module = (out / "ramfx-menu.so").read_bytes()
trigger = (out / "ramfx-trigger.so").read_bytes()
if hashlib.sha256(module).digest() not in trigger:
    raise SystemExit("trigger does not contain the module SHA-256")
print("R7 chunked package:", out)
print("module:", len(module), hashlib.sha256(module).hexdigest())
print("trigger:", len(trigger), hashlib.sha256(trigger).hexdigest())
PY
