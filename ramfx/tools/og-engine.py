#!/usr/bin/env python3
"""og-engine.py -- reference OG patch engine (host-side QEMU harness).

Implements the production patch logic against live QEMU guest memory:
  locate-by-signature -> verify stock -> write -> readback verify -> rollback on failure
The same logic ports to the camera CP via cp_mem; only the memory-access
channel differs (here: /proc/pid/mem of the qemu process).

usage: og-engine.py {status|apply|restore} [--rescan]
state cache: /root/ogscan-ref/engine-state.json (hit addresses per boot)
"""
import json, os, sys

DESIGN = "/root/ogscan-ref/designs/ogsq_fx30_v2.json"
STATE = "/root/ogscan-ref/engine-state.json"
CHUNK = 16 * 1024 * 1024


def qemu_pid():
    for p in os.listdir("/proc"):
        if p.isdigit():
            try:
                if b"qemu-system" in open("/proc/%s/cmdline" % p, "rb").read():
                    return int(p)
            except Exception:
                pass
    return None


def regions(pid):
    out = []
    with open("/proc/%d/maps" % pid) as f:
        for line in f:
            parts = line.split()
            if len(parts) < 2 or "r" not in parts[1]:
                continue
            s, e = (int(x, 16) for x in parts[0].split("-"))
            if e - s >= 0x100000:
                out.append((s, e))
    return out


def find_all(mem, regs, needle, cap=8):
    hits = []
    ln = len(needle)
    for s, e in regs:
        pos = s
        overlap = b""
        while pos < e and len(hits) < cap:
            n = min(CHUNK, e - pos)
            try:
                data = os.pread(mem, n, pos)
            except OSError:
                break
            buf = overlap + data
            base = pos - len(overlap)
            i = 0
            while len(hits) < cap:
                i = buf.find(needle, i)
                if i < 0:
                    break
                hits.append(base + i)
                i += 1
            overlap = buf[-(ln - 1):] if ln > 1 else b""
            pos += n
        if len(hits) >= cap:
            break
    return hits


def scan_sites(pid, design):
    """single memory pass searching all probes at once, then full-length confirm"""
    mem = os.open("/proc/%d/mem" % pid, os.O_RDWR)
    regs = regions(pid)
    probes = []  # (site_key, probe32, stock, patched)
    maxlen = 0
    for p in design["patches"]:
        addr = int(p["addr"], 16)
        stock = bytes.fromhex(p["old"])
        patched = bytes.fromhex(p["new"])
        probes.append((hex(addr), stock[:32], stock, patched))
        maxlen = max(maxlen, len(stock))
    hits = {k: [] for k, _, _, _ in probes}  # key -> [va]
    cap = 8
    # small regions first: evidence shows the CP tables live in a dedicated ~1.4GB
    # memory object, not the 24GB main RAM. the big region is scanned only for
    # sites still missing after the small ones are done.
    small = [(s, e) for s, e in regs if e - s < 4 * 1024**3]
    big = [(s, e) for s, e in regs if e - s >= 4 * 1024**3]

    def sweep(reglist):
        for s, e in reglist:
            pos = s
            overlap = b""
            while pos < e:
                n = min(CHUNK, e - pos)
                try:
                    data = os.pread(mem, n, pos)
                except OSError:
                    break
                buf = overlap + data
                base = pos - len(overlap)
                for key, probe, _, _ in probes:
                    if len(hits[key]) >= cap:
                        continue
                    i = 0
                    while len(hits[key]) < cap:
                        i = buf.find(probe, i)
                        if i < 0:
                            break
                        hits[key].append(base + i)
                        i += 1
                overlap = buf[-(maxlen - 1):]
                pos += n

    sweep(small)
    missing = [k for k, _, _, _ in probes if not hits[k]]
    if missing:
        print("small regions miss %d sites, scanning main RAM" % len(missing), file=sys.stderr)
        sweep(big)
    sites = {}
    for key, _, stock, patched in probes:
        copies = []
        for h in hits[key]:
            if any(c["va"] == h for c in copies):
                continue
            try:
                full = os.pread(mem, len(stock), h)
            except OSError:
                continue
            if full == stock:
                copies.append({"va": h, "state": "stock"})
            elif full == patched:
                copies.append({"va": h, "state": "patched"})
        sites[key] = copies
    os.close(mem)
    return sites


def load_state():
    try:
        st = json.load(open(STATE))
        if st.get("pid") == qemu_pid():
            return st
    except Exception:
        pass
    return None


def get_sites(pid, design, rescan):
    st = None if rescan else load_state()
    if st and st.get("sites"):
        first = design["patches"][0]
        key = hex(int(first["addr"], 16))
        copies = st["sites"].get(key, [])
        if copies:
            mem = os.open("/proc/%d/mem" % pid, os.O_RDONLY)
            stock = bytes.fromhex(first["old"])
            patched = bytes.fromhex(first["new"])
            ok = False
            for c in copies:
                try:
                    if os.pread(mem, len(stock), c["va"]) in (stock, patched):
                        ok = True
                        break
                except OSError:
                    pass
            os.close(mem)
            if ok:
                return st["sites"], True
    sites = scan_sites(pid, design)
    json.dump({"pid": pid, "sites": sites}, open(STATE, "w"))
    return sites, False


def cmd_status(pid, design, rescan):
    sites, cached = get_sites(pid, design, rescan)
    mem = os.open("/proc/%d/mem" % pid, os.O_RDONLY)
    for p in design["patches"]:
        key = hex(int(p["addr"], 16))
        stock = bytes.fromhex(p["old"])
        patched = bytes.fromhex(p["new"])
        copies = sites.get(key, [])
        states = []
        for c in copies:
            try:
                cur = os.pread(mem, len(stock), c["va"])
            except OSError:
                states.append("unreadable")
                continue
            states.append("stock" if cur == stock else "patched" if cur == patched else "corrupt")
        tag = "PATCHED" if states and all(s == "patched" for s in states) else \
              "STOCK" if states and all(s == "stock" for s in states) else \
              "MIXED" if states else "MISSING"
        print("%s %-8s copies=%d %s" % (key, tag, len(copies), " ".join(states)))
    os.close(mem)
    print("cache=%s" % ("hit" if cached else "scan"))


def cmd_apply(pid, design, rescan):
    sites, _ = get_sites(pid, design, rescan)
    mem = os.open("/proc/%d/mem" % pid, os.O_RDWR)
    written = []
    fail = 0
    for p in design["patches"]:
        key = hex(int(p["addr"], 16))
        stock = bytes.fromhex(p["old"])
        patched = bytes.fromhex(p["new"])
        copies = sites.get(key, [])
        if not copies:
            print("%s MISSING -- abort" % key)
            fail = 1
            break
        site_ok = True
        for c in copies:
            try:
                cur = os.pread(mem, len(stock), c["va"])
            except OSError:
                cur = b""
            if cur == patched:
                continue
            if cur != stock:
                print("%s @%x verify-stock FAIL -- abort" % (key, c["va"]))
                site_ok = False
                break
            os.pwrite(mem, patched, c["va"])
            rb = os.pread(mem, len(patched), c["va"])
            if rb != patched:
                print("%s @%x readback FAIL -- abort" % (key, c["va"]))
                site_ok = False
                break
            written.append((c["va"], stock))
        if not site_ok:
            fail = 1
            break
        print("%s applied (%d copies)" % (key, len(copies)))
    if fail:
        print("rolling back %d writes" % len(written))
        for va, stock in reversed(written):
            os.pwrite(mem, stock, va)
    else:
        print("OG APPLY COMPLETE -- %d sites" % len(design["patches"]))
    os.close(mem)
    return fail


def cmd_restore(pid, design, rescan):
    sites, _ = get_sites(pid, design, rescan)
    mem = os.open("/proc/%d/mem" % pid, os.O_RDWR)
    for p in design["patches"]:
        key = hex(int(p["addr"], 16))
        stock = bytes.fromhex(p["old"])
        patched = bytes.fromhex(p["new"])
        n = 0
        for c in sites.get(key, []):
            try:
                cur = os.pread(mem, len(stock), c["va"])
            except OSError:
                continue
            if cur == patched:
                os.pwrite(mem, stock, c["va"])
                if os.pread(mem, len(stock), c["va"]) == stock:
                    n += 1
        print("%s restored %d copies" % (key, n))
    print("OG RESTORE COMPLETE")
    os.close(mem)
    return 0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    rescan = "--rescan" in sys.argv
    if not args:
        print(__doc__)
        return 2
    pid = qemu_pid()
    if not pid:
        print("no qemu process")
        return 1
    design = json.load(open(DESIGN))
    cmd = args[0]
    if cmd == "status":
        cmd_status(pid, design, rescan)
        return 0
    if cmd == "apply":
        return cmd_apply(pid, design, rescan)
    if cmd == "restore":
        return cmd_restore(pid, design, rescan)
    print("unknown command")
    return 2


if __name__ == "__main__":
    sys.exit(main())
