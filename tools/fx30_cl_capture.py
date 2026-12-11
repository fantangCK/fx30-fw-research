#!/usr/bin/env python3
"""FX30 CL capture: read Creative-Look-related coprocessor memory from a real
camera, read-only, through the ArcaneLantern kit's proven service-partition
channel. RAM-only: the helper library is written to the service partition,
loaded once and deleted in the same session; nothing persists on the camera.

  python tools/fx30_cl_capture.py plan                          regions and boundaries, no camera
  python tools/fx30_cl_capture.py pin                           sha256 of the built helper
  python tools/fx30_cl_capture.py capture --go --firmware-shown 6.01
  python tools/fx30_cl_capture.py analyze <session-dir>         offline scan of captured pages

The helper (tools/clcapture/libJit_clcapture.so) is built in WSL:
  bash tools/clcapture/build_clcapture.sh
"""
import argparse
import hashlib
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
CL = HERE / "clcapture"
LIB_FILE = CL / "libJit_clcapture.so"
KIT_CT6 = ROOT / "reference" / "fx30-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
FIRMWARE, MODEL = "6.01", "ILME-FX30"

REGIONS = [
    ("cl_lmat", 0x1329000, 8, "lmat runtime table (registry 0x013298C8 len 0x7000)"),
    ("cl_chroma", 0x1327000, 2, "chroma runtime table (registry 0x013273C8 len 0x2000)"),
    ("cl_pre", 0x1320000, 7, "sweep before chroma: descriptor hunt"),
    ("cl_post", 0x1330000, 16, "sweep after lmat: descriptor hunt"),
    ("cl_postimg", 0x106D000, 16, "right after static image end 0x106c4a8: runtime-built zone"),
    ("matrix", 0x1038000, 2, "sensor register matrix (kit stock range)"),
    ("sizetable", 0x155D000, 1, "movie size table (kit stock range)"),
    ("records", 0x20D9000, 3, "stored drive records (kit stock range)"),
]


def lib_sha():
    if not LIB_FILE.is_file():
        raise SystemExit(f"{LIB_FILE} not built. Run in WSL: bash tools/clcapture/build_clcapture.sh")
    return hashlib.sha256(LIB_FILE.read_bytes()).hexdigest()


def command_plan(_a):
    total = 0
    print("CL capture regions (CP virtual addresses, camera/kit coordinates):")
    for name, va, pages, why in REGIONS:
        total += pages
        print(f"  {name:10s} {va:#010x} +{pages * 4096:#06x}  ({pages} pages)  {why}")
    print(f"total {total} pages = {total * 4} KiB binary, ~{total * 8 + 100} KiB hex in the result file")
    print("\nread-only: every transfer is coprocessor->buffer (sen_dma direction 0);")
    print("the only write is the result file on the RAM disk. Battery pull undoes nothing because nothing changes.")
    print("helper pin:", lib_sha() if LIB_FILE.is_file() else "(not built)")


def command_pin(_a):
    print(lib_sha())


def command_capture(a):
    sys.path.insert(0, str(KIT_CT6))
    sys.path.insert(0, str(KIT_CT6.parent / "CT1_usb_first_contact"))
    sys.path.insert(0, str(KIT_CT6 / "helper"))
    sys.path.insert(0, str(KIT_CT6 / "helper_fx30"))
    import ct1_common as c  # noqa: E402
    import ct6_level1_run as R  # noqa: E402
    import fx30_run as F  # noqa: E402

    sha = lib_sha()
    # Mirror fx30_run.use(), but pointed at the CL-capture build. Level 102 =
    # "outside the A7 IV runner's levels": none of its level-specific code runs,
    # same as the stock dump library this build is shaped on.
    R.LEVEL, R.DESIGN = 102, "og4k_data_v1"
    R.LIB, R.LIB_SHA256 = LIB_FILE, sha
    R.check_result, R.known_answer, R.run_helper, R.make_sim = F.check_result, F.known_answer, F.run_helper, F.make_sim
    F.WHICH = "dump"  # the result parser's wording/level text our build matches
    R.KNOWN_LIBS = F.known_libs()
    R.KNOWN_LIBS[sha] = "this project's CL-capture library"
    c.EXPECTED_FIRMWARE = FIRMWARE
    lib = R.library()

    if not a.go or a.firmware_shown != FIRMWARE:
        raise SystemExit(f"A live run needs --go and --firmware-shown {FIRMWARE} (the version the camera's menu shows). Nothing was sent.")

    R.refusals(lib)
    F.selftest(lib)  # the flow must pass on the simulated camera on the day, before the real one
    print("selftest passed; connecting to the camera")
    import platform
    import time

    import ct1_stage2_service as service
    R.CLEAR_SHA = a.clear_result or F.last_saved_sha()
    with c.Session("fx30_clcap", test="CT6") as session:
        session.results.update(firmware_shown_on_camera=a.firmware_shown, model=MODEL, which="clcapture",
                               library_sha256=sha, pc={"platform": platform.platform(), "python": sys.version.split()[0]})
        inner = service.connect(session)
        try:
            R.service_session(session, inner, lambda cam: R.body_run(session, cam, lib), lib)
            facts = session.results.get("ct6", {}).get("result")
            if facts:
                pages = facts.pop("_pages", {})
                saved = []
                for addr, (name, blob) in sorted(pages.items()):
                    fn = "cp_%s_%08x.bin" % (name, addr)
                    session.save_bytes(fn, blob)
                    saved.append(fn)
                print(f"session complete: {len(saved)} page blobs saved")
                for fn in saved[:60]:
                    print("  ", fn)
                print(f"session dir: {session.dir}")
            else:
                print("session ended without a result; see the session log")
        finally:
            time.sleep(3)
            c.print_pnp(session, "after the stop request")
            out = session.results.get("ct6", {})
            print("Library sent: %s. On the camera now: %s." % (
                "yes" if out.get("library_sent") else "no",
                {False: "no (confirmed)", True: "YES", None: "UNKNOWN"}[out.get("library_on_camera_after")]))


# ---------------------------------------------------------------- offline scan

def scan_pages(blob, base_va):
    """U0D white-preserving 3x3 Q10 grids + gamma trailer constants in one blob."""
    import numpy as np
    hits = {"u0d": [], "gamma": []}
    n = len(blob) // 2 * 2
    arr = np.frombuffer(blob[:n], dtype="<i2").astype(np.int32)
    if len(arr) > 12:
        r0 = arr[:-8] + arr[1:-7] + arr[2:-6]
        r1 = arr[3:-5] + arr[4:-4] + arr[5:-3]
        r2 = arr[6:-2] + arr[7:-1] + arr[8:]
        ok = (abs(r0 - 1024) < 124) & (abs(r1 - 1024) < 124) & (abs(r2 - 1024) < 124)
        d0, d1, d2 = arr[:-8], arr[4:-4], arr[8:]
        ok &= (d0 > 500) & (d0 < 1700) & (d1 > 500) & (d1 < 1700) & (d2 > 500) & (d2 < 1700)
        hits["u0d"] = sorted({int(h) for h in np.nonzero(ok)[0]})
    # gamma trailer: 0x02010000 followed by 0x04050403 (u32le) — decoded-curve signature
    for i in range(0, len(blob) - 8, 4):
        if blob[i:i + 4] == struct.pack("<I", 0x02010000) and blob[i + 4:i + 8] == struct.pack("<I", 0x04050403):
            hits["gamma"].append(i // 4)
    return hits


def chains(positions, step=9, minlen=8):
    """Group hit positions (in i16 units) into chains spaced `step` apart."""
    out, cur, last = [], [], None
    for p in positions:
        if last is not None and p == last + step:
            cur.append(p)
        else:
            if len(cur) >= minlen:
                out.append(cur)
            cur = [p]
        last = p
    if len(cur) >= minlen:
        out.append(cur)
    return out


def command_analyze(a):
    import numpy as np
    d = Path(a.session_dir)
    files = sorted(d.glob("cp_cl_*.bin")) or sorted(d.rglob("cp_cl_*.bin"))
    if not files:
        raise SystemExit(f"no cp_cl_*.bin in {d}")
    print(f"scanning {len(files)} captured pages in {d}")
    # stitch contiguous regions by VA
    blobs = {}
    for f in files:
        parts = f.stem.split("_")
        name, va = "_".join(parts[1:-1]), int(parts[-1], 16)
        blobs.setdefault(name, []).append((va, f.read_bytes()))
    total_u0d = total_gamma = 0
    for name, chunks in sorted(blobs.items()):
        chunks.sort()
        data = b"".join(b for _, b in chunks)
        base = chunks[0][0]
        hits = scan_pages(data, base)
        u0d_chains = chains(hits["u0d"], step=9, minlen=16)
        print(f"{name:10s} {base:#010x} {len(data):#x} bytes: u0d hits {len(hits['u0d'])}, "
              f"chains(>=16) {len(u0d_chains)}, gamma sigs {len(hits['gamma'])}")
        for ch in u0d_chains[:8]:
            byte_off = ch[0] * 2
            print(f"    u0d chain at {base + byte_off:#010x} len {len(ch)} grids (slot candidate, 32 grids = full slot)")
        for g in hits["gamma"][:8]:
            print(f"    gamma signature near {base + g * 4 - 129 * 4:#010x} (curve base estimate)")
        total_u0d += len(u0d_chains)
        total_gamma += len(hits["gamma"])
    print(f"\ntotal: {total_u0d} u0d chain candidates, {total_gamma} gamma signatures")
    if not total_u0d:
        print("no matrix chains in this capture - expected if the runtime tables are uninitialized,")
        print("or the descriptors/tables live outside the round-1 regions; widen the sweep next round")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("plan", help="show capture regions and boundaries")
    sub.add_parser("pin", help="print the helper's sha256")
    p = sub.add_parser("capture", help="deploy the read-only helper and fetch memory pages")
    p.add_argument("--go", action="store_true")
    p.add_argument("--firmware-shown")
    p.add_argument("--clear-result", metavar="SHA256")
    p = sub.add_parser("analyze", help="offline scan of captured pages")
    p.add_argument("session_dir")
    a = ap.parse_args(argv)
    {"plan": command_plan, "pin": command_pin, "capture": command_capture, "analyze": command_analyze}[a.cmd](a)


if __name__ == "__main__":
    main()
