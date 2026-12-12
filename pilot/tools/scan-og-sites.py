#!/usr/bin/env python3
# scan-og-sites.py -- locate the FX30 4K OG patch sites in QEMU guest RAM.
# WSL host side, root. Verifies that the camera-validated patch targets are
# actually present in the running guest and reports their host VAs.
#
# Signatures are stock bytes from the fx30-open-gate-test design (content is
# coordinate-independent; QEMU repack shifts addresses but not content).
# NOTE: in QEMU the cpapp plaintext is shifted down by 0x108000 vs the true
# camera coordinates -- the scan reports what is THERE, machinery dev uses it.
import os, sys, json

CHUNK = 32 * 1024 * 1024
OVERLAP = 8192

def find_qemu_pid():
    for pid in os.listdir('/proc'):
        if not pid.isdigit():
            continue
        try:
            with open('/proc/%s/cmdline' % pid, 'rb') as f:
                if b'qemu-system' in f.read():
                    return int(pid)
        except Exception:
            pass
    return None

def scan_regions(pid):
    regs = []
    with open('/proc/%d/maps' % pid) as f:
        for line in f:
            parts = line.split()
            if len(parts) < 2 or 'r' not in parts[1]:
                continue
            start, end = (int(x, 16) for x in parts[0].split('-'))
            size = end - start
            name = parts[-1] if len(parts) >= 6 else ''
            if size < 0x100000:
                continue
            if name.startswith('/') :
                continue
            regs.append((start, size))
    return regs

def load_signatures():
    if len(sys.argv) > 1:
        designs = sys.argv[1]
    else:
        here = os.path.dirname(os.path.abspath(__file__))
        designs = os.path.join(here, '..', '..', 'reference', 'fx30-open-gate-test',
                               'windows', 'tools', 'modding', 'designs')
    sigs = []
    ogsq = json.load(open(os.path.join(designs, 'ogsq_fx30_v2.json')))
    for p in ogsq['patches']:
        stock = bytes.fromhex(p['old'])
        # use up to 48 bytes as signature; the small tables are unique in full
        sigs.append((p['addr'], p.get('kind', '?'), stock[:48], len(stock),
                     p.get('note', '')[:60]))
    return sigs

def main():
    pid = find_qemu_pid()
    if not pid:
        print('NO_QEMU'); return 1
    sigs = load_signatures()
    print('pid', pid, 'signatures', len(sigs))
    mem = os.open('/proc/%d/mem' % pid, os.O_RDONLY)
    hits = {}  # addr -> list of host va
    for base, size in scan_regions(pid):
        pos = 0
        prev_tail = b''
        while pos < size:
            n = min(CHUNK, size - pos)
            try:
                buf = os.pread(mem, n, base + pos)
            except OSError:
                pos += n; prev_tail = b''; continue
            hay = prev_tail + buf
            off0 = pos - len(prev_tail)
            for addr, kind, sig, ln, note in sigs:
                start = 0
                while len(hits.setdefault(addr, [])) < 4:
                    i = hay.find(sig, start)
                    if i < 0:
                        break
                    hits[addr].append(base + off0 + i)
                    start = i + 1
            prev_tail = hay[-OVERLAP:]
            pos += n
    os.close(mem)
    print('%-12s %-4s %-6s %s' % ('cp_va', 'kind', 'hits', 'note'))
    found = 0
    for addr, kind, sig, ln, note in sigs:
        hs = hits.get(addr, [])
        if hs:
            found += 1
        print('%-12s %-4s %-6d %s  %s' % (addr, kind, len(hs),
              ' '.join(hex(h) for h in hs[:2]), note))
    print('FOUND %d/%d sites in guest RAM' % (found, len(sigs)))
    return 0

if __name__ == '__main__':
    sys.exit(main())
