#!/usr/bin/env python3
"""FX30 RAMFX native-menu service loader.

This uses the same libJit service channel as the ArcaneLantern kit: one
SHA-256-pinned helper is written to /tmp/jiritsu/libJit.so, dlopen()ed once by
the camera, and deleted again in the same USB service session.  The helper's
menu hooks are RAM-only; the service-partition file is a temporary transport
artifact and is not a start-up loader.

  python tools/fx30_ramfx_menu.py plan
  python tools/fx30_ramfx_menu.py selftest
  python tools/fx30_ramfx_menu.py dry-run
  python tools/fx30_ramfx_menu.py load --go --firmware-shown 6.01
  python tools/fx30_ramfx_menu.py remove --go --firmware-shown 6.01
"""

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
LIB_FILE = ROOT / "ramfx" / "prebuilt" / "fx30-6.01" / "ramfx-menu.so"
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


def command_plan(_a):
    data, sha = verified_lib()
    print("RAMFX native-menu service loader")
    print(f"  library: {LIB_FILE}")
    print(f"  bytes:   {len(data)}")
    print(f"  sha256:  {sha}")
    print("\nWhat one load does:")
    print("  1. checks DeviceInfo.xml against the FX30 6.01 update file")
    print("  2. writes the pinned library once as /tmp/jiritsu/libJit.so")
    print("  3. the camera dlopen()s it inside im.elf; the constructor validates appFw.so preimages")
    print("  4. the library pins itself against libJiritsu's dlclose(), then publishes the menu")
    print("  5. the PC deletes the service-partition file in the same session and reads the RAM-disk result")
    print("\nBoundary: the menu and hooks are RAM-only, but the transport file is written to the camera's")
    print("service partition flash before being deleted. This is not a strict zero-flash-write mechanism.")
    print("RAW/Burst rows call stock setters and OG rows use the RAM enforcement hooks only when selected;")
    print("settings may persist through Sony's normal path. OS rows are informational in this build.")


def command_pin(_a):
    _data, sha = verified_lib()
    print(sha)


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


def command_selftest(_a):
    _c, _R, _F, lib, sha = setup_kit()
    print(f"library SHA-256: {sha}")
    selftest(lib, verbose=True)
    print("all checks passed; nothing was sent to any device")


def command_dry_run(_a):
    _c, R, _F, lib, _sha = setup_kit()
    selftest(lib)
    print("\n".join(R.dry_run_lines(lib)))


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


def print_outcome(session):
    facts = session.results.get("ct6", {}).get("result", {}).get("s3", {})
    if not facts:
        print("No parsed RAMFX result was received.")
        return 2
    print("RAMFX outcome: %s (reason=%s)" % (facts.get("outcome"), facts.get("reason")))
    print("  process=%s pid=%s appfw_base=%s" % (facts.get("process"), facts.get("pid"), facts.get("appfw_base")))
    print("  pin=%s puremem=%s" % (facts.get("pin"), facts.get("puremem")))
    if facts.get("problem_lines"):
        for line in facts["problem_lines"][:8]:
            print("  " + line)
    if not facts.get("ok"):
        print("The menu was not published. Cold boot is not required unless the camera misbehaves; no hook was installed.")
        return 3
    if not facts.get("puremem_ok"):
        print("WARNING: the puremem monitor did not start; OG rows may be unavailable, but the base menu is installed.")
    print("The RAMFX menu is installed until im.elf exits. Verify Setup -> Operation Customize before using any setter row.")
    print("Cold-boot recovery check: battery out for 10 seconds, then confirm the RAMFX entry is gone.")
    return 0


def run_session(a, remove_only=False):
    c, R, _F, lib, sha = setup_kit()
    R.refusals(lib)
    selftest(lib)
    print("simulation self-test passed; connecting to the camera")
    import ct1_stage2_service as service
    R.CLEAR_SHA = a.clear_result or last_saved_sha(c)
    rc = 1
    with c.Session("fx30_ramfx_menu", test="CT6") as session:
        session.results.update(firmware_shown_on_camera=a.firmware_shown, model=MODEL, which=WHICH,
                               library_sha256=sha, pc={"platform": platform.platform(), "python": sys.version.split()[0]})
        if sys.platform == "win32":
            import fx30_driver
            inner = fx30_driver.connect(service.connect, session, c.StopTest)
        else:
            inner = service.connect(session)
        try:
            body = R.body_remove_only if remove_only else R.body_run
            R.service_session(session, inner, lambda cam: body(session, cam, lib), lib)
            rc = 0 if remove_only else print_outcome(session)
            print("session directory: %s" % session.dir)
        finally:
            time.sleep(3)
            c.print_pnp(session, "after the stop request")
            out = session.results.get("ct6", {})
            print("Library sent: %s. On the camera now: %s." % (
                "yes" if out.get("library_sent") else "no",
                {False: "no (confirmed)", True: "YES", None: "UNKNOWN"}[out.get("library_on_camera_after")]))
    return rc


def command_load(a):
    if not a.go or a.firmware_shown != FIRMWARE:
        raise SystemExit(f"a live load needs --go and --firmware-shown {FIRMWARE}. Nothing was sent.")
    return run_session(a)


def command_remove(a):
    if not a.go or a.firmware_shown != FIRMWARE:
        raise SystemExit(f"cleanup needs --go and --firmware-shown {FIRMWARE}. Nothing was sent.")
    return run_session(a, remove_only=True)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("plan", help="show the mechanism and boundaries")
    sub.add_parser("pin", help="print the pinned library SHA-256")
    sub.add_parser("selftest", help="run the simulated service-flow checks")
    sub.add_parser("dry-run", help="print the exact simulated service packet sequence")
    for name, helptext in (("load", "install the RAMFX menu in RAM"), ("remove", "delete a leftover service library only")):
        p = sub.add_parser(name, help=helptext)
        p.add_argument("--go", action="store_true")
        p.add_argument("--firmware-shown")
        p.add_argument("--clear-result", metavar="SHA256")
    a = ap.parse_args(argv)
    handlers = {
        "plan": command_plan,
        "pin": command_pin,
        "selftest": command_selftest,
        "dry-run": command_dry_run,
        "load": command_load,
        "remove": command_remove,
    }
    return handlers[a.cmd](a)


if __name__ == "__main__":
    raise SystemExit(main())
