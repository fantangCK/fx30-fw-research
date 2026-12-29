#!/usr/bin/env bash
# Use the pinned Himpq/Pilot build scripts without editing the submodule.
set -euo pipefail
pilot=$(cd "$(dirname "$0")/.." && pwd)
up="$pilot/upstream"
if [[ ${1:-} != --ap-only ]]; then
    export PILOT_SYSROOT=${PILOT_SYSROOT:-/root/fx30/fx30-qemu/runtime/analysis/menu-root}
    for lib in libc.so.6 libdl.so.2 libpthread.so.0; do
        [[ -f "$PILOT_SYSROOT/lib/$lib" ]] || { echo "Missing FX30 sysroot: $PILOT_SYSROOT/lib/$lib" >&2; exit 2; }
    done
fi
export FX30_CC=${PILOT_CC:-aarch64-linux-gnu-gcc}
export PILOT_MODEL=fx30
export PYTHONDONTWRITEBYTECODE=1
unset PILOT_VERSION
python3 - "$pilot" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import pilot_flash as pf
pf.require_upstream()
pf.completed_map(write=False)
pf.require_cp_writer()
PY
stage=$(mktemp -d /tmp/fx30-framework.XXXXXXXX)
trap 'rm -f -- "$stage/cc" "$stage/pilot_ap_flash.so" "$stage/pilot_fx30.so"; rmdir -- "$stage"' EXIT
export PILOT_CC="$stage/cc"
FX30_DSO=$(python3 "$up/tools/pilot_tool/models.py" fx30 dso_path)
export FX30_DSO
# The upstream AP writer defaults to the legacy soname. The upstream DSO
# exceeds 64 KiB with GCC 13's default 64 KiB segment alignment.
cat > "$PILOT_CC" <<'SH'
#!/usr/bin/env bash
set -eu
if [[ ${FX30_BUILD_AP:-0} == 1 ]]; then
    exec "$FX30_CC" -DPILOT_BOOTSTRAP_PATH=\"$FX30_DSO\" \
        -DPILOT_BOOTSTRAP_TMP_PATH=\"${FX30_DSO%/*}/.${FX30_DSO##*/}.tmp\" "$@"
fi
exec "$FX30_CC" -Wl,-z,max-page-size=4096 -Wl,-z,common-page-size=4096 "$@"
SH
chmod 700 "$PILOT_CC"
FX30_BUILD_AP=1 PILOT_FLASH_OUT="$stage/pilot_ap_flash.so" bash "$up/patch/build_pilot_ap_flash.sh"
if [[ ${1:-} != --ap-only ]]; then
    PILOT_OUT="$stage/pilot_fx30.so" bash "$up/patch/build_pilot_dso.sh"
    versions=$(readelf -W -V "$stage/pilot_fx30.so" | awk '/Name: GLIBC_/ {print $3}' | sort -u)
    [[ $versions == GLIBC_2.17 ]] || { echo "Unexpected GLIBC: $versions" >&2; exit 1; }
fi
python3 - "$pilot" "$stage" <<'PY'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import pilot_flash as pf
stage = Path(sys.argv[2])
writer = stage / 'pilot_ap_flash.so'
dso = stage / 'pilot_fx30.so'
pf.require_ap_writer(writer)
if dso.exists():
    pf.install_dso(dso.read_bytes(), str(dso))
pf.WORK.mkdir(parents=True, exist_ok=True)
pf.atomic_write(pf.WRITER, writer.read_bytes())
print(f'[OK] {pf.WRITER}')
if dso.exists():
    sys.exit(pf.cmd_dso_check())
PY
