#!/usr/bin/env python3
"""Shared result parser and simulator for chunked RAMFX. Legacy cleanup only."""

import argparse
import hashlib
import json
import platform
import re
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
CAPTURES = ROOT / "captures"  # session/log output root: never inside reference/
LIB_FILE = None
KIT_CT6 = ROOT / "reference" / "fx30-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
FIRMWARE, MODEL = "6.01", "ILME-FX30"
WHICH = "ramfx_menu"
LEGACY_LIBS = {
    "abddb1081520d91e7753d833275e19760083b74c3feeef7e9475a0b5f14f36b2":
        "the 2025-12 preload-only RAMFX package",
}


def verified_lib():
    checksum = LIB_FILE.with_suffix(".so.sha256")
    if not LIB_FILE.is_file() or not checksum.is_file():
        raise SystemExit(f"missing {LIB_FILE} or its .sha256 file")
    data = LIB_FILE.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    expected = checksum.read_text(encoding="ascii").strip()
    if expected != f"{sha}  {LIB_FILE.name}":
        raise SystemExit(f"{LIB_FILE} SHA-256 does not match {checksum}")
    if len(data) > 65520:
        raise SystemExit(f"{LIB_FILE} is too large for one service upload: {len(data)} bytes")
    return data, sha


def check_result(data):
    """Parse the helper's small result file into the keys ct6_level1_run prints."""
    text = data.decode("utf8", "replace")
    lines = text.splitlines()
    fields = {}
    for line in lines:
        key, sep, value = line.partition(" ")
        if sep:
            fields[key] = value
    outcome = fields.get("install", "UNKNOWN")
    reason = fields.get("reason", "missing")
    pin = fields.get("pin", "missing")
    try:
        puremem = int(fields.get("puremem", "-999"))
    except ValueError:
        puremem = -999
    try:
        euid = int(fields.get("euid", "-1"))
    except ValueError:
        euid = -1
    problems = [ln for ln in lines if ln.startswith("!!")]
    if outcome != "PUBLISHED":
        problems.append(f"!! install {outcome}: {reason}")
    if outcome == "PUBLISHED" and not pin.startswith("self-reference"):
        problems.append(f"!! pin state is {pin}")
    s3 = {
        "outcome": outcome,
        "reason": reason,
        "ok": outcome == "PUBLISHED",
        "pin": pin,
        "puremem": puremem,
        "puremem_ok": puremem == 0,
        "pid": fields.get("pid"),
        "process": fields.get("process"),
        "self": fields.get("self"),
        "appfw": fields.get("appfw"),
        "appfw_base": fields.get("appfw_base"),
        "problem_lines": problems,
    }
    return {
        "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "header_ok": bool(lines) and lines[0] == "ramfxmenu 1 for ILME-FX30 6.01",
        "euid": euid,
        "sections": [ln for ln in lines if ln.startswith("== ")],
        "problems": len(problems),
        "complete": bool(lines) and lines[-1] == "== done",
        "s3": s3,
    }


def run_helper(data):
    """Canned successful camera answer for the service-flow simulation."""
    del data
    text = (
        "ramfxmenu 1 for ILME-FX30 6.01\n"
        "euid 0\n"
        "pid 534\n"
        "process im.elf\n"
        "self /tmp/jiritsu/libJit.so\n"
        "appfw /usr/lib/appFw.so\n"
        "appfw_base 0x7f528cc000\n"
        "pin self-reference+nodelete\n"
        "install PUBLISHED\n"
        "reason none\n"
        "puremem 0\n"
        "== done\n"
    )
    return text.encode(), "canned"


def setup_kit():
    data, sha = verified_lib()
    sys.path.insert(0, str(KIT_CT6))
    sys.path.insert(0, str(KIT_CT6.parent / "CT1_usb_first_contact"))
    sys.path.insert(0, str(KIT_CT6 / "helper"))
    sys.path.insert(0, str(KIT_CT6 / "helper_fx30"))
    import ct1_common as c  # noqa: E402
    c.PRIVATE_ROOT = CAPTURES  # session dirs and last_saved_sha scan must stay out of reference/
    import ct6_level1_run as R  # noqa: E402
    import fx30_run as F  # noqa: E402

    R.LEVEL, R.DESIGN = 1700, "ramfx_menu_v1"
    R.LIB, R.LIB_SHA256 = LIB_FILE, sha
    R.check_result = check_result
    R.known_answer = F.known_answer
    R.run_helper = run_helper
    R.make_sim = F.make_sim
    R.KNOWN_LIBS = F.known_libs()
    R.KNOWN_LIBS[sha] = "this project's RAMFX menu service library"
    R.KNOWN_LIBS.update(LEGACY_LIBS)
    c.EXPECTED_FIRMWARE = FIRMWARE
    return c, R, F, R.library(), sha


def selftest(lib, verbose=False):
    import ct1_common as c  # noqa: E402
    c.PRIVATE_ROOT = CAPTURES  # session dirs and last_saved_sha scan must stay out of reference/
    import ct6_level1_run as R  # noqa: E402

    done = []

    def check(cond, what):
        if not cond:
            raise AssertionError("self-test failed: " + what)
        done.append(what)

    W, D = "SET_FILE2", "FILE_DELETE2"
    s, sim, stopped = R.simulate(lib, R.body_run)
    r = s.results.get("ct6", {})
    check(not stopped and not sim.unexpected and R.sent(s).count(W) == 1 and R.sent(s).count(D) == 1,
          "normal run: one write, one delete, nothing off the list")
    check(R.sent(s).index(D) < len(R.sent(s)) - 2 and R.sent(s)[-1] == "GET_FILE2",
          "normal run: the delete comes before the result is read")
    check(R.LIB_PATH.decode() not in sim.fs and sim.loads == 1,
          "normal run: the library was loaded once and is gone afterwards")
    f = r.get("result", {}).get("s3", {})
    check(f.get("ok") and f.get("pin") == "self-reference+nodelete" and f.get("puremem_ok"),
          "normal run: the RAMFX result is PUBLISHED and pinned")
    check(r.get("result", {}).get("header_ok") and r.get("result", {}).get("complete"),
          "normal run: the result header and completion marker parse")

    lp = R.LIB_PATH.decode()
    s, sim, stopped = R.simulate(lib, R.body_run, files={lp: b"someone else's"})
    check(stopped and W not in R.sent(s) and D not in R.sent(s),
          "a foreign libJit.so on the camera: stops, nothing written, nothing deleted")
    s, sim, stopped = R.simulate(lib, R.body_run, files={"/tmp_wbshd/readcheck_result.txt": b"old"})
    check(stopped and W not in R.sent(s), "a result already on the RAM disk: stops, nothing written")
    s, sim, stopped = R.simulate(lib, R.body_run, files={"/tmp/jbusy": b""})
    check(stopped and W not in R.sent(s), "/tmp/jbusy present: stops, nothing written")
    s, sim, stopped = R.simulate(lib, R.body_run, files={"/usr/share/pmbp/DeviceInfo.xml": b"<other camera/>"})
    check(stopped and len(R.sent(s)) == 2, "another DeviceInfo.xml: stops after the known-answer read")
    s, sim, stopped = R.simulate(lib, R.body_run, fault="load")
    check(stopped and R.sent(s).count(D) == 1 and lp not in sim.fs,
          "a camera that cannot load the library: it is still deleted")
    s, sim, stopped = R.simulate(lib, R.body_run, files={lp: lib})
    names = R.sent(s)
    check(not stopped and names.count(D) == 2 and names.count(W) == 1 and names.index(D) < names.index(W)
          and lp not in sim.fs and sim.loads == 1,
          "this library left by an interrupted run: deleted first, then the normal run")
    s, sim, stopped = R.simulate(lib, R.body_run, files={lp: lib}, fault="sticky")
    check(stopped and W not in R.sent(s) and R.sent(s).count(D) == 1 and sim.fs.get(lp) == lib,
          "a leftover library the camera will not delete: stops, nothing written")
    check(len(R.refusals(lib)) == 15, "the guard refuses the 15 listed malformed or dangerous packets")

    if verbose:
        for line in done:
            print("PASS  " + line)
    return done


def last_saved_sha(c):
    """SHA-256 of the newest result saved by this RAMFX loader, or None."""
    root = c.PRIVATE_ROOT
    if not root.is_dir():
        return None
    for folder in sorted((p for p in root.iterdir() if p.is_dir() and p.name.startswith("CT6_")), reverse=True):
        try:
            manifest = json.loads((folder / "manifest.json").read_text(encoding="utf8"))
            results = manifest.get("results", {})
            if results.get("which") != WHICH:
                continue
            return results["ct6"]["result"]["sha256"]
        except (OSError, KeyError, TypeError, ValueError):
            continue
    return None


def run_session(a):
    c, R, _F, lib, sha = setup_kit()
    R.refusals(lib)
    selftest(lib)
    print("simulation self-test passed; connecting to the camera")
    import ct1_stage2_service as service
    R.CLEAR_SHA = a.clear_result or last_saved_sha(c)
    rc = 1
    with c.Session("fx30_ramfx_menu", test="CT6", root=CAPTURES) as session:
        session.results.update(firmware_shown_on_camera=a.firmware_shown, model=MODEL, which=WHICH,
                               library_sha256=sha, pc={"platform": platform.platform(), "python": sys.version.split()[0]})
        if sys.platform == "win32":
            import fx30_driver
            inner = fx30_driver.connect(service.connect, session, c.StopTest)
        else:
            inner = service.connect(session)
        try:
            body = R.body_remove_only
            R.service_session(session, inner, lambda cam: body(session, cam, lib), lib)
            rc = 0
            print("session directory: %s" % session.dir)
        finally:
            time.sleep(3)
            c.print_pnp(session, "after the stop request")
            out = session.results.get("ct6", {})
            print("Library sent: %s. On the camera now: %s." % (
                "yes" if out.get("library_sent") else "no",
                {False: "no (confirmed)", True: "YES", None: "UNKNOWN"}[out.get("library_on_camera_after")]))
    return rc


def main(argv=None):
    global LIB_FILE
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action", choices=["remove"])
    ap.add_argument("module", type=Path, help="Archived module with its .sha256 file")
    ap.add_argument("--go", action="store_true")
    ap.add_argument("--firmware-shown")
    ap.add_argument("--clear-result", metavar="SHA256")
    a = ap.parse_args(argv)
    if not a.go or a.firmware_shown != FIRMWARE:
        ap.error("cleanup needs --go and --firmware-shown 6.01")
    LIB_FILE = a.module
    return run_session(a)


if __name__ == "__main__":
    raise SystemExit(main())
