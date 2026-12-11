#!/usr/bin/env python3
# examine neighborhood of file 0xba4750 (the 0x00dfxxxx 6+1 hit) at stride 0x1c
import numpy as np
pt = open('/root/cp-scan/pt-region.bin', 'rb').read()
FILE_LO = 0xa90000

def u32at(fileoff):
    o = fileoff - FILE_LO
    return np.frombuffer(pt[o:o+4], dtype='<u4')[0]

base = 0xba4750
print('neighborhood of %#x at stride 0x1c (28):' % base)
for k in range(-4, 12):
    off = base + k * 0x1c
    vals = [u32at(off + j * 4) for j in range(7)]
    same6 = len(set(vals[:6])) == 1
    print('  %c file %#08x: main=%#010x x6=%s tail=%#010x' % (
        '*' if k == 0 else ' ', off, vals[0], 'Y' if same6 else 'n', vals[6]))

# also scan whole 0xba0000-0xbb0000 for any 28B-stride aligned 6+1 records
arr = np.frombuffer(pt, dtype='<u4')
lo, hi = (0xba0000 - FILE_LO) // 4, (0xbb0000 - FILE_LO) // 4
count = 0
for i in range(lo, hi - 7):
    w = arr[i:i+7]
    if w[0] != 0 and len(set(w[:6].tolist())) == 1 and w[6] != w[0] and 0x40000 < w[0] < 0x4000000:
        count += 1
        if count <= 10:
            print('hit file %#08x main=%#010x tail=%#010x' % (i * 4 + FILE_LO, w[0], w[6]))
print('total 6+1 hits in 0xba0000-0xbb0000:', count)
