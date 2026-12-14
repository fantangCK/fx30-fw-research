#!/usr/bin/env python3
"""FX30 6.01 PAL HS 4K 50p OG: pinned N100/N101 with the stock kit flow.

The encoder payloads come from fx30-senser-map's research/og50p-fx30-601
branch. The upstream FX30 kit supplies the other three verified steps and
its guarded USB session, readback, cleanup and simulation checks.

    python tools/fx30_ramfx_og50p.py apply --dry-run
    python tools/fx30_ramfx_og50p.py apply --selftest
    python tools/fx30_ramfx_og50p.py apply
    python tools/fx30_ramfx_og50p.py putback
"""

import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
KIT = (ROOT / "reference/fx30-open-gate-test/windows/tools/camera_tests"
       / "CT6_memory_read_check")
ASSETS = ROOT / "ramfx/prebuilt/fx30-6.01"
N100 = ("libJit_fx30_L19_50p.so",
        "a44867abaf9549e58f222d4e8c3057e8cdcd0560aae8700df58cff482e0f18d8")
N101 = ("libJit_fx30_L20_50p.so",
        "76a2ac0f74e8bd728fa453f400acfda9d7efdc961c6c6695dbd12f4049051496")


def checked_asset(item):
    name, expected = item
    path = ASSETS / name
    if not path.is_file():
        raise SystemExit(f"Missing pinned OG 50p payload: {path}. Nothing was sent.")
    data = path.read_bytes()
    if len(data) > 65520 or hashlib.sha256(data).hexdigest() != expected:
        raise SystemExit(f"OG 50p payload size/hash mismatch: {path}. Nothing was sent.")


class AssetRoot:
    """Resolve only the two added payloads outside the upstream kit checkout."""

    def __init__(self, original):
        self.original = original

    def __truediv__(self, name):
        if name in (N100[0], N101[0]):
            return ASSETS / name
        return self.original / name


def main():
    checked_asset(N100)
    checked_asset(N101)
    sys.path.insert(0, str(KIT))
    sys.path.insert(0, str(KIT.parent / "CT1_usb_first_contact"))
    import fx30_run as run
    import fx30_apply as apply

    run.S3 = AssetRoot(run.S3)
    run.WRITE_STEPS["N19"] = (N100[0], N100[1],
                              "N100: 6.01 encoder + PAL HS 50p descriptor group")
    run.WRITE_STEPS["L20"] = (N101[0], N101[1],
                              "N101: put back the N100 encoder sites")
    run.PINS["N19"] = N100
    run.PINS["L20"] = N101
    apply.STEPS["apply"] = ("L5", "L16", "N19")
    apply.RUNNER = Path(__file__).resolve()

    if len(sys.argv) > 1 and sys.argv[1] in run.PINS:
        run.main()  # called by fx30_apply's simulated and live per-step runner
    else:
        if len(sys.argv) < 2 or sys.argv[1] not in ("apply", "putback"):
            raise SystemExit("Choose apply or putback. Nothing was sent.")
        unsupported = {"--57", "--variant-b", "--no-screen", "--no-meta",
                       "--ddxbase", "--ibis-roll-lock", "--replug"}
        chosen = unsupported.intersection(sys.argv[2:])
        if chosen:
            raise SystemExit(f"Unsupported OG 50p option: {', '.join(sorted(chosen))}. Nothing was sent.")
        apply.main()


if __name__ == "__main__":
    main()
