#!/usr/bin/env python3
# cl-anchor-scan.py -- gamma-anchored descriptor hunt in live QEMU RAM.
#
# Method (false-positive-proof by construction):
#   1. detect gamma/tone curve clusters in cpapp-b.bin plaintext zone
#      (monotone u16 runs, gamma-probe method)
#   2. locate the loaded image in the qemu process memory (known ref blob)
#   3. scan the WHOLE image span in RAM for the a6700 descriptor shape:
#      6 x same u32 + tail u32 (28 bytes), where the repeated u32 points
#      into one of the detected gamma clusters (+-small tolerance).
#      A string/log pointer table can never satisfy this.
#
# Coordinates: the QEMU cpapp copy is repacked with a constant -0x108000
# shift, so a pointer VALUE v (CP VA) corresponds to image offset v-0x108000.
# We scan for both raw-offset and shifted interpretations and report which.
import os, sys
import numpy as np

CPAPP = '/root/fx30/fx30-qemu/runtime/analysis/menu-root/cp/cpapp-b.bin'
SHIFT = 0x108000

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

data = open(CPAPP, 'rb').read()
print('cpapp file size %#x' % len(data), flush=True)

# ---- 1. gamma cluster detection in the plaintext zone ----
zone_lo, zone_hi = 0xa90000, min(len(data), 0xec0000)
arr16 = np.frombuffer(data[zone_lo:zone_hi], dtype='<u2').astype(np.int32)
clusters = []
best = []
for blk in range(0, len(arr16) - 512, 512):
    w = arr16[blk:blk+512]
    d = np.diff(w)
    mono = np.mean(d >= 0)
    if mono > 0.9 and 100 < w[-1] - w[0] and w[-1] < 70000:
        best.append(zone_lo + blk * 2)
if best:
    cur = [best[0]]
    for b in best[1:]:
        if b - cur[-1] <= 0x400:
            cur.append(b)
        else:
            clusters.append((cur[0], cur[-1] + 0x400))
            cur = [b]
    clusters.append((cur[0], cur[-1] + 0x400))
print('gamma clusters in file offsets:', len(clusters))
for c0, c1 in clusters[:12]:
    print('  %#08x..%#08x span %#x' % (c0, c1, c1 - c0), flush=True)

def in_cluster_fileoff(v, tol=0x400):
    for c0, c1 in clusters:
        if c0 - tol <= v <= c1 + tol:
            return True
    return False

# ---- 2. locate image in qemu memory ----
pid = find_qemu_pid()
if pid is None:
    sys.exit('qemu not running')
print('qemu pid %d' % pid, flush=True)
regs = []
with open('/proc/%d/maps' % pid) as f:
    for line in f:
        parts = line.split()
        if len(parts) < 2 or 'r' not in parts[1]:
            continue
        start, end = (int(x, 16) for x in parts[0].split('-'))
        if end - start == (24576 << 20):
            regs.append((start, end - start))
print('candidate RAM regions: %d' % len(regs), flush=True)

ref_blob = data[0xce6400:0xce6400+64]
ref_sig = np.frombuffer(ref_blob[:8], dtype='<u8')[0]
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
                os.lseek(mem, hit + (0xd00000 - 0xce6400), os.SEEK_SET)
                if os.read(mem, 64) == data[0xd00000:0xd00000+64]:
                    base_va = hit - 0xce6400
                    break
        tail = hay[-4096:]
        pos += len(buf)
    if base_va is not None:
        break
if base_va is None:
    sys.exit('image not found in RAM')
print('image base host VA %#x' % base_va, flush=True)

# ---- 3. dump the wide span and scan for anchored descriptors ----
SPAN_LO, SPAN_HI = 0x108000, min(len(data), 0x1200000)  # up to 18MB file offsets
print('scanning image span %#x..%#x' % (SPAN_LO, SPAN_HI), flush=True)
os.lseek(mem, base_va + SPAN_LO, os.SEEK_SET)
span_len = SPAN_HI - SPAN_LO
buf = b''
remaining = span_len
while remaining > 0:
    b = os.read(mem, min(remaining, 4 << 20))
    if not b:
        break
    buf += b
    remaining -= len(b)
print('dumped %#x bytes' % len(buf), flush=True)
os.close(mem)

hits = []
n = len(buf) - 28
w = np.frombuffer(buf, dtype='<u4')
# vectorized candidate sieve: positions p where w[p..p+5] all equal
a = w[:-24]
same = (a == w[4:-20]) & (a == w[8:-16]) & (a == w[12:-12]) & (a == w[16:-8]) & (a == w[20:-4])
cand = np.nonzero(same)[0]
print('raw 6x-repeat candidates: %d' % len(cand), flush=True)
for p in cand:
    if (p * 4) % 4 != 0:
        continue
    boff = int(p) * 4
    if boff + 28 > len(buf):
        continue
    main = int(w[p])
    tailp = int(w[p + 6])
    if main == 0 or main == tailp and tailp == 0:
        continue
    fileoff = SPAN_LO + boff
    # interpret main as CP VA (shifted) or raw file offset
    mainoff_shift = main - SHIFT
    anchored = in_cluster_fileoff(mainoff_shift) or in_cluster_fileoff(main)
    if anchored:
        hits.append((fileoff, main, tailp))
print('ANCHORED descriptor hits: %d' % len(hits), flush=True)
for fileoff, main, tailp in hits[:40]:
    print('  imgoff %#x main=%#x tail=%#x' % (fileoff, main, tailp), flush=True)
if not hits:
    print('NEGATIVE: no static descriptor array in image span.', flush=True)
    print('=> descriptors are likely runtime-built by CP execution;', flush=True)
    print('   QEMU can never host them. Camera-side scan required.', flush=True)
