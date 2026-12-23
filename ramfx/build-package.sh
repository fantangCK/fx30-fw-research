#!/usr/bin/env bash
# Build the camera module package, its exact service parts and the bound trigger.
set -euo pipefail
export RAMFX_DIAGNOSTICS=0
if [[ ${1:-} == --diagnostics ]]; then
    export RAMFX_DIAGNOSTICS=1
    shift
fi
if [ "$#" -ne 2 ]; then
    echo "usage: $0 [--diagnostics] CAMERA_ROOT OUTPUT_DIR" >&2
    exit 2
fi
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
CAMERA_ROOT="$(realpath "$1")"
OUT="$(realpath "$2")"
export RAMFX_RELEASE=1 RAMFX_LOOK_RECOVERY=1 RAMFX_PB_TEST2=0 RAMFX_PB_EXACT=1 RAMFX_CL_RB_TEST=0 RAMFX_CL_DIAG=0
CANDIDATE="$HERE"
if [ -e "$OUT" ] && [ -n "$(find "$OUT" -mindepth 1 -print -quit 2>/dev/null || true)" ]; then
    echo "output directory must be empty or absent: $OUT" >&2
    exit 1
fi
mkdir -p "$OUT"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
bash "$CANDIDATE/build-camera.sh" "$CAMERA_ROOT" "$STAGE/module" >/dev/null
aarch64-linux-gnu-strip --strip-unneeded "$STAGE/module/ramfx-menu.so" -o "$STAGE/ramfx-menu.so"
install -m 0444 "$STAGE/ramfx-menu.so" "$OUT/ramfx-menu.so"
(cd "$OUT" && sha256sum ramfx-menu.so >ramfx-menu.so.sha256)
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
print("Camera package:", out)
print("module:", len(module), hashlib.sha256(module).hexdigest())
print("trigger:", len(trigger), hashlib.sha256(trigger).hexdigest())
PY
