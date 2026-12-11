#!/usr/bin/env python3
# desc-pattern.py -- scan for Sony 28-byte descriptors: u32 x6 repeated + u32 tail.
# a6700 anatomy: stock descs point into a 0x00deXXXX-ish zone; tail ptr = +0x240-ish.
import numpy as np

pt = open('/root/cp-scan/pt-region.bin', 'rb').read()
FILE_LO = 0xa90000
arr = np.frombuffer(pt, dtype='<u4')
n = len(arr)

# positions where arr[i]==arr[i+1]==...==arr[i+5] and arr[i+6]!=arr[i] and arr[i]!=0
a = arr
same6 = (a[:-6] == a[1:-5]) & (a[1:-5] == a[2:-4]) & (a[2:-4] == a[3:-3]) & \
        (a[3:-3] == a[4:-2]) & (a[4:-2] == a[5:-1])
valid = same6 & (a[:-6] != 0) & (a[6:] != a[:-6])
# require plausible pointer magnitude (256KB..64MB)
valid &= (a[:-6] > 0x40000) & (a[:-6] < 0x4000000) & (a[6:] > 0x40000) & (a[6:] < 0x4000000)
idx = np.nonzero(valid)[0]
print('6+1 descriptor-pattern hits: %d' % len(idx))

# cluster consecutive hits (aligned records overlap when adjacent)
records = []
for i in idx:
    v0, v6 = int(a[i]), int(a[i + 6])
    records.append((i * 4 + FILE_LO, v0, v6))
# dedupe: hits inside a previous record run
seen = set()
out = []
for foff, v0, v6 in records:
    key = (foff, v0, v6)
    if key in seen:
        continue
    seen.add(key)
    out.append((foff, v0, v6))
print('unique: %d' % len(out))
for foff, v0, v6 in out[:40]:
    print('  file %#08x: main=%#010x tail=%#010x delta=%#x' % (foff, v0, v6, abs(v6 - v0)))

# histogram of main pointer zones
if out:
    mains = np.array([r[1] for r in out], dtype=np.uint32)
    tails = np.array([r[2] for r in out], dtype=np.uint32)
    print('main ptr zones (1MB):', np.bincount(mains >> 20, minlength=64).argsort()[::-1][:6])
    print('tail ptr zones (1MB):', np.bincount(tails >> 20, minlength=64).argsort()[::-1][:6])
    # do records form a periodic table? deltas between consecutive file offsets
    foffs = sorted(set(r[0] for r in out))
    if len(foffs) > 4:
        d = np.diff(foffs)
        vals, cnt = np.unique(d, return_counts=True)
        order = np.argsort(cnt)[::-1][:5]
        print('file-offset delta histogram:', [(hex(vals[o]), int(cnt[o])) for o in order])
