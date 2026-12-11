#!/usr/bin/env python3
# desc-scan.py -- dump the plaintext CP image region from live RAM and hunt
# for descriptor tables via pointer-cluster analysis.
import os, sys
import numpy as np

CPAPP = '/root/fx30/fx30-qemu/runtime/analysis/menu-root/cp/cpapp-b.bin'
OUT = '/root/cp-scan/pt-region.bin'
FILE_LO, FILE_HI = 0xa90000, 0xe00000

def find_qemu_pid():
    for pid in os.listdir('/proc'):
        if not pid.isdigit():
            continue
        try:
            cl = open('/proc/%s/cmdline' % pid, 'rb').read()
            if b'qemu-system' in cl and b'-m' in cl:
                return int(pid)
        except Exception:
            pass
    return None

# reuse bridge scan: locate the image quickly via the ref probe
sys.path.insert(0, '/root')
data = open(CPAPP, 'rb').read()
ref_blob = data[0xce6400:0xce6400+64]
ref_sig = np.frombuffer(ref_blob[:8], dtype='<u8')[0]

pid = find_qemu_pid()
regs = []
with open('/proc/%d/maps' % pid) as f:
    for line in f:
        parts = line.split()
        if len(parts) < 2 or 'r' not in parts[1]:
            continue
        start, end = (int(x, 16) for x in parts[0].split('-'))
        size = end - start
        if size == (24576 << 20):
            regs.append((start, size))
print('pid %d, %d candidate RAM regions' % (pid, len(regs)), flush=True)

mem = os.open('/proc/%d/mem' % pid, os.O_RDONLY)
base_va = None
CHUNK = 64 * 1024 * 1024
for rstart, rsize in regs:
    pos = 0
    tail = b''
    while pos < rsize and base_va is None:
        want = min(CHUNK, rsize - pos)
        try:
            os.lseek(mem, rstart + pos, os.SEEK_SET)
            buf = os.read(mem, want)
        except OSError:
            break
        if not buf:
            break
        hay = tail + buf
        arr = np.frombuffer(hay, dtype='<u8')
        idx = np.nonzero(arr == ref_sig)[0]
        for i in idx:
            boff = i * 8
            if hay[boff:boff+64] == ref_blob:
                hit = rstart + pos - len(tail) + boff
                # verify siblings
                os.lseek(mem, hit + (0xd00000 - 0xce6400), os.SEEK_SET)
                chk = os.read(mem, 64)
                if chk == data[0xd00000:0xd00000+64]:
                    base_va = hit - 0xce6400
                    print('image base VA %#x' % base_va, flush=True)
                    break
        tail = hay[-4096:]
        pos += len(buf)
if base_va is None:
    sys.exit('image not found')

# dump plaintext region
os.lseek(mem, base_va + FILE_LO, os.SEEK_SET)
pt = b''
remaining = FILE_HI - FILE_LO
while remaining > 0:
    b = os.read(mem, min(remaining, 1 << 20))
    if not b:
        break
    pt += b
    remaining -= len(b)
open(OUT, 'wb').write(pt)
print('dumped %d bytes to %s' % (len(pt), OUT), flush=True)

# sanity: plaintext region in ram matches file?
same = sum(1 for i in range(0, len(pt) - 8, 4096) if pt[i:i+64] == data[FILE_LO + i:FILE_LO + i+64])
total = len(range(0, len(pt) - 8, 4096))
print('sampled blocks identical to file: %d/%d' % (same, total), flush=True)

# pointer cluster analysis: histogram of u32 values (4-byte aligned)
arr = np.frombuffer(pt, dtype='<u4')
v = arr[(arr > 0x1000) & (arr < 0x4000000)]  # plausible CP VA magnitude (<64MB)
print('plausible ptr-ish u32 count: %d' % len(v), flush=True)
# bucket by 1MB
buckets = np.bincount((v >> 20), minlength=64)
order = np.argsort(buckets)[::-1]
print('top 1MB buckets (addr-range: count):')
for b in order[:12]:
    if buckets[b] == 0:
        break
    print('  %#010x..%#010x: %d' % (b << 20, (b + 1) << 20, buckets[b]), flush=True)
os.close(mem)
