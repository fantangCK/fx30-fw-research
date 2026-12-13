#!/usr/bin/env bash
# Build a Pilot-only observer against the staged QEMU workspace.
set -euo pipefail
kit="$1"
output="$2"
scratch="$(mktemp -d)"
trap 'rm -rf -- "$scratch"' EXIT

mkdir -p "$scratch/guest/ui" "$scratch/tools" "$scratch/runtime/analysis"
cp -as "$kit/guest/ui/." "$scratch/guest/ui/"
unlink "$scratch/guest/ui/gui-model-wire.c"
python3 - "$kit/guest/ui/gui-model-wire.c" "$scratch/guest/ui/gui-model-wire.c" <<'PY'
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text()
original = '    if (word(p) || word(p + 4) != bytes - 8) return -1;'
replacement = '''    if (word(p + 4) != bytes - 8) return -1;
    /* Pilot can send the GUI model types as standalone records.
     * Validate the packet envelope and retain these layouts as opaque. */
    if (word(p)) {
        unsigned int kind = word(p);
        if (kind < 0x10 || kind > 0x1f || bytes <= 8 ||
            bytes > GUI_MODEL_MAX_BYTES + 8)
            return -1;
        *out = (struct gui_model_batch){.records = 1, .opaque = 1};
        return 0;
    }'''
if source.count(original) != 1:
    raise SystemExit('Unsupported QEMU GUI model decoder revision')
Path(sys.argv[2]).write_text(source.replace(original, replacement))
PY
cp "$kit/tools/build-ui.sh" "$scratch/tools/"
ln -s "$kit/runtime/analysis/menu-root" "$scratch/runtime/analysis/menu-root"
bash "$scratch/tools/build-ui.sh"
install -m 0555 "$scratch/runtime/analysis/ui/menu-observe.so" "$output"
