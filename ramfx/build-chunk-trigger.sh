#!/usr/bin/env bash
# Build the small service trigger for one validated ramfx-parts directory.
set -euo pipefail
if [ "$#" -ne 3 ]; then
    echo "usage: $0 CAMERA_LIB_ROOT PARTS_DIR OUTPUT_DIR" >&2
    exit 2
fi
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
LIB="$(realpath "$1/lib")"
PARTS="$(realpath "$2")"
OUT="$(realpath "$3")"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"
READELF="${AARCH64_READELF:-aarch64-linux-gnu-readelf}"
test -f "$LIB/libc.so.6"
test -f "$PARTS/manifest.json"
mkdir -p "$OUT"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
python3 - "$PARTS/manifest.json" "$STAGE/chunk-manifest.h" <<'PYGEN'
import json
import sys
from pathlib import Path

manifest = json.loads(Path(sys.argv[1]).read_bytes())
parts = manifest["parts"]
if not parts or len(parts) > 16 or manifest["model"] != "ILME-FX30" or manifest["firmware"] != "6.01":
    raise SystemExit("unsupported chunk manifest")
total = manifest["bytes"]
if total != sum(p["bytes"] for p in parts) or total < 1 or total > 983040:
    raise SystemExit("invalid chunk sizes")
if any(not p["name"].startswith("ramfx-") or not p["name"].endswith(".part") or "/" in p["name"] for p in parts):
    raise SystemExit("invalid part name")
def arr(hextext):
    raw = bytes.fromhex(hextext)
    if len(raw) != 32:
        raise SystemExit("invalid SHA-256")
    return ",".join("0x%02x" % b for b in raw)
lines = [
    "#ifndef RAMFX_CHUNK_MANIFEST_H",
    "#define RAMFX_CHUNK_MANIFEST_H",
    "struct chunk_part { const char *path; unsigned bytes; unsigned char sha256[32]; };",
    f"#define chunk_total_bytes ((size_t){total}u)",
    f"#define chunk_part_count {len(parts)}u",
    "static const unsigned char chunk_whole_sha256[32] = {" + arr(manifest["sha256"]) + "};",
    "static const struct chunk_part chunk_parts[] = {",
]
for part in parts:
    lines.append('    {"/tmp/jiritsu/%s", %su, {%s}},' % (part["name"], part["bytes"], arr(part["sha256"])))
lines += ["};", "#endif"]
Path(sys.argv[2]).write_text("\n".join(lines) + "\n")
PYGEN
"$CC" -std=c11 -Os -fno-asynchronous-unwind-tables -fno-unwind-tables -Wall -Wextra -Werror \
    -fPIC -fvisibility=hidden -fno-stack-protector -mno-outline-atomics -shared -nostdlib \
    -Wl,--no-undefined,-z,max-page-size=0x1000 -Wl,-soname,ramfx-chunk-trigger.so \
    -I"$STAGE" -o "$OUT/ramfx-trigger.so" "$HERE/modules/menu/diagnostics/chunk-trigger.c" \
    -L "$LIB" -l:libdl.so.2 -l:libc.so.6
versions="$("$READELF" --version-info --wide "$OUT/ramfx-trigger.so")"
top="$(sed -nE 's/.*Name: (GLIBC_[0-9.]+).*/\1/p' <<< "$versions" | sort -Vu | tail -1)"
if [[ -z "$top" || "$(printf '%s\n' "$top" GLIBC_2.17 | sort -Vu | tail -1)" != GLIBC_2.17 ]]; then
    echo "GLIBC cap violation in ramfx-trigger.so: ${top:-version table missing}" >&2
    exit 1
fi
sha256sum "$OUT/ramfx-trigger.so" | sed 's# .*/#  #' > "$OUT/ramfx-trigger.so.sha256"
cat "$OUT/ramfx-trigger.so.sha256"
