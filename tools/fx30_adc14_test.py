#!/usr/bin/env python3
"""FX30 6.01 ADC14 test orchestrator (menu 6 -> 4 -> 6 in fx30.py).

Drives the one-time USB helper libraries of tools/adc14 through the open-gate kit's
own session machinery (ct6_level1_run.body_run: known-answer DeviceInfo check, leftover
library handling, SHA-256-pinned write, result read-back, library removal -- one service
session per phase, nothing persistent on the camera).

Phases:
  probe        read-only: report the enum-table state (STOCK / ADC14-FORCED / ADC12-FORCED / ...)
  force-a000   write the enum table so both full-size entries select 0xa000 (ADC14 candidate)
  force-a100   write the enum table so both select 0xa100 (ADC12 control)
  restore      converge the table back to stock (works from any forced state)
  run          the interactive A/B workflow (probe -> force -> shoot -> probe -> restore)

Every library is pinned by the SHA-256 in tools/adc14/pins.json AND re-checked against the
build-time constant below; a mismatch stops everything before anything is sent.
The CP writes are RAM-only: a cold boot undoes them. PDT writes (the RAW format byte) are
a different, persistent mechanism handled by tools/pdt_lossless_raw.py -- see the workflow
notes printed by `run`.

  python tools/fx30_adc14_test.py probe
  python tools/fx30_adc14_test.py force-a000
  python tools/fx30_adc14_test.py restore
  python tools/fx30_adc14_test.py run
"""
import hashlib
import json
import re
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
CAPTURES = ROOT / "captures"  # session/log output root: never inside reference/
ADC14 = HERE / "adc14"
KIT = ROOT / "reference" / "fx30-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"

sys.path.insert(0, str(KIT))
sys.path.insert(0, str(KIT.parent / "CT1_usb_first_contact"))   # ct1_common, ct1_stage2_service

LIBS = {
    "probe":      ("libJit_adc14_check.so", "adc14_check (read-only state check)"),
    "force-a000": ("libJit_adc14_a000.so",  "adc14a000_fx30_v1: force both full-size entries to 0xa000 (ADC14 candidate)"),
    "force-a100": ("libJit_adc14_a100.so",  "adc12a100_fx30_v1: force both full-size entries to 0xa100 (ADC12 control)"),
    "restore":    ("libJit_adc14_stock.so", "adc14stock_fx30_v1: converge the table back to stock"),
}
PINKEY = {"probe": "check", "force-a000": "a000", "force-a100": "a100", "restore": "stock"}

VERDICT_RE = re.compile(r"^adc14 verdict: (\S+)", re.M)


def load_kit():
    import ct1_common as c
    c.PRIVATE_ROOT = CAPTURES  # session dirs and last_saved_sha scan must stay out of reference/
    import ct6_level1_run as R
    import fx30_run as F
    return c, R, F


STATE = ADC14 / "state.json"


def state_read():
    return json.loads(STATE.read_text()) if STATE.is_file() else {}


def state_write(st):
    STATE.write_text(json.dumps(st, indent=1) + "\n", encoding="utf8")


def pinned(phase):
    pins = json.loads((ADC14 / "pins.json").read_text())
    sha, size = pins[PINKEY[phase]]
    name, what = LIBS[phase]
    data = (ADC14 / name).read_bytes()
    if hashlib.sha256(data).hexdigest() != sha or len(data) != size:
        raise SystemExit(f"{name} is not the pinned build (pins.json says {sha[:16]}.../{size}). Nothing was sent.")
    return data, sha, what


def emulation_gate():
    """The kit's rule: the flow must pass in emulation on the day, before the real camera.
    Runs the ADC14 unicorn emulation (22 cases over these exact pinned builds)."""
    import subprocess
    r = subprocess.run([sys.executable, str(ADC14 / "emu_adc14.py")], capture_output=True, text=True)
    if r.returncode or "all emulation cases pass" not in r.stdout:
        print(r.stdout[-2000:])
        print(r.stderr[-2000:])
        raise SystemExit("the ADC14 emulation does not pass on this machine. Nothing was sent.")
    print("[gate] emulation: all cases pass")


def run_phase(phase, quiet=False):
    """One service session for one phase. Returns (result-file text, outcome facts).

    Uses fx30_run's own wiring: its 6.01 known-answer check, its result parsing, its
    leftover-library list. The kit's pre-camera flow simulation (emu_built) is not in this
    repository copy; its place is taken by tools/adc14/emu_adc14.py, which is run first
    every time and models these exact libraries transfer-for-transfer.
    """
    emulation_gate()
    c, R, F = load_kit()
    data, sha, what = pinned(phase)
    name = LIBS[phase][0]

    # the FX30 wiring, as fx30_run.use() does it, pointed at this phase's library.
    # NOTE on LEVEL: the kit maps its write steps to 200+ (L16 -> 216) precisely so that
    # body_run's ct6-template report branches (LEVEL in (16,17), expecting a level1617
    # facts shape this kit does not produce) never fire. 16 here would crash the report
    # AFTER the result is already saved; 216 matches no branch and the run finishes clean.
    R.LEVEL, R.DESIGN, R.LIB, R.LIB_SHA256 = 216, PINKEY[phase], ADC14 / name, sha
    R.check_result, R.known_answer = F.check_result, F.known_answer
    F.WHICH = "L16" if phase != "probe" else "check"   # fx30_run.check_result reads its module global
    allpins = json.loads((ADC14 / "pins.json").read_text())
    R.KNOWN_LIBS = F.known_libs()
    R.KNOWN_LIBS.update({allpins[PINKEY[p]][0]: f"adc14 {p} library" for p in LIBS})

    # the result file of the previous phase is still on the RAM disk (a cold boot is NOT
    # allowed mid-test: it would erase the force). body_run deletes it first when its
    # SHA-256 is passed as CLEAR_SHA -- exactly the kit's --clear-result mechanism.
    st = state_read()
    R.CLEAR_SHA = st.get("last_result_sha256")

    import ct1_stage2_service as service
    print(f"[{phase}] connecting (camera in USB service mode)...")
    with c.Session("adc14_" + phase, test="CT6", root=CAPTURES) as session:
        session.results.update(model="ILME-FX30", firmware="6.01", adc14_phase=phase, library_sha256=sha)
        inner = service.connect(session)
        lib = R.library()
        try:
            R.service_session(session, inner, lambda cam: R.body_run(session, cam, lib), lib)
        finally:
            time.sleep(3)
    folder = Path(str(session.dir)) if session.dir else None
    text = ""
    if folder:
        f = folder / "readcheck_result.txt"
        if f.is_file():
            raw = f.read_bytes()
            text = raw.decode("utf8", "replace")
            st["last_result_sha256"] = hashlib.sha256(raw).hexdigest()
            st["last_phase"] = phase
            state_write(st)
    return text, session


def verdict_of(text):
    m = VERDICT_RE.search(text)
    return m.group(1) if m else None


def outcome_of(text):
    if "DONE: every site holds the target bytes" in text:
        return "DONE"
    if "NOTHING TO DO" in text:
        return "NOTHING TO DO"
    if "UNDO INCOMPLETE" in text:
        return "UNDO INCOMPLETE"
    if "NOT DONE" in text:
        return "NOT DONE"
    return "UNKNOWN"


def phase_probe():
    text, _ = run_phase("probe")
    v = verdict_of(text)
    print(f"[probe] verdict: {v or 'NO VERDICT LINE'}")
    for ln in text.splitlines():
        if ln.startswith(("entry[", "enum line", "guard")):
            print("  " + ln)
    return v


def phase_write(phase):
    text, _ = run_phase(phase)
    oc = outcome_of(text)
    print(f"[{phase}] outcome: {oc}")
    if oc not in ("DONE", "NOTHING TO DO"):
        for ln in text.splitlines():
            if ln.startswith(("!!", "site ", "guard")):
                print("  " + ln)
        raise SystemExit(f"{phase} did not complete ({oc}). Read the lines above; if in doubt cold-boot the camera (the CP table is RAM-only).")
    return oc


def interactive():
    print(__doc__)
    print("== ADC14 interactive A/B workflow ==")
    print()
    print("PDT sequencing reminder: the PDT RAW-format byte is PERSISTENT (tools/pdt_lossless_raw.py),")
    print("the CP enum-table write is RAM-ONLY. If the PDT step needs a reboot, do PDT first,")
    print("reboot, THEN this CP flow -- a cold boot after the force erases it.")
    print()
    input("1. camera connected in service mode, stock state expected. Enter to probe...")
    v = phase_probe()
    if v != "STOCK":
        print(f"!! state is {v}, not STOCK. If FOREIGN/NOT READY: do NOT write. Stop here.")
        if input("type 'go on' to continue anyway: ").strip() != "go on":
            return
    input("2. Enter to force ADC14 candidate (0xa000)...")
    phase_write("force-a000")
    v = phase_probe()
    print(f"   probe now: {v} (expect ADC14-FORCED)")
    print()
    print("3. NOW: unplug USB, shoot the PWM/stripe test chart in stills mode.")
    print("   Take the reference shots. Do NOT cold-boot (the force would be gone).")
    input("   When done, replug USB in service mode. Enter to force the ADC12 control (0xa100)...")
    phase_write("force-a100")
    v = phase_probe()
    print(f"   probe now: {v} (expect ADC12-FORCED)")
    print()
    print("4. NOW: unplug again, shoot the SAME frames as the control set.")
    input("   When done, replug. Enter to restore stock...")
    phase_write("restore")
    v = phase_probe()
    print(f"   probe now: {v} (expect STOCK)")
    print()
    print("Done. Compare the two sets: histogram/linearity of the stripe pattern.")
    print("Remember to restore the PDT byte with tools/pdt_lossless_raw.py if you changed it.")


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in (*LIBS, "run"):
        print(__doc__)
        return 1
    what = sys.argv[1]
    if what == "run":
        interactive()
    elif what == "probe":
        phase_probe()
    else:
        phase_write(what)
    return 0


if __name__ == "__main__":
    sys.exit(main())
