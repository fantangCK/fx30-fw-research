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
CANDIDATE="$HERE/r7-candidate"
UNSTRIPPED_SHA="81fa4845f7f4eff3603c521e894c9a8abef62d44afba66f2fc0a72246a221ee1"
STRIPPED_SHA="957e69a6c602e2cc1a77b45f9c95b84c8f5d852b6dfa58a70aaf429eb33a4844"
if [ -e "$OUT" ] && [ -n "$(find "$OUT" -mindepth 1 -print -quit 2>/dev/null || true)" ]; then
    echo "output directory must be empty or absent: $OUT" >&2
    exit 1
fi
mkdir -p "$OUT"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
bash "$CANDIDATE/build-camera.sh" "$CAMERA_ROOT" "$STAGE/module" >/dev/null
printf '%s  %s\n' "$UNSTRIPPED_SHA" "$STAGE/module/ramfx-menu.so" | sha256sum --check --status
aarch64-linux-gnu-strip --strip-unneeded "$STAGE/module/ramfx-menu.so" -o "$STAGE/ramfx-menu.so"
printf '%s  %s\n' "$STRIPPED_SHA" "$STAGE/ramfx-menu.so" | sha256sum --check --status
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
