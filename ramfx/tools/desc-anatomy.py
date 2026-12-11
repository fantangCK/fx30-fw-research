#!/usr/bin/env python3
# desc-anatomy.py -- hunt 28-byte descriptor records in the plaintext region dump.
# Hypothesis (wildcard): descriptor = 28B record with several CP VAs pointing at
# gamma/u0d/u01 tables. Cluster of interest: 0x01b00000..0x01c00000.
import numpy as np

pt = open('/root/cp-scan/pt-region.bin', 'rb').read()
FILE_LO = 0xa90000
arr = np.frombuffer(pt, dtype='<u4')

LO, HI = 0x01b00000, 0x01c00000
incluster = (arr >= LO) & (arr < HI)

# find positions where >=3 cluster pointers appear within a 7-u32 (28B) window
hits = []
idx = np.nonzero(incluster)[0]
print('cluster ptr count: %d' % len(idx))
# density map: count of cluster ptrs per 28B window, stride 4B
w = np.zeros(len(arr) - 6, dtype=np.int32)
for k in range(7):
    w += incluster[k:k + len(w)].astype(np.int32)
cand = np.nonzero(w >= 3)[0]
print('28B windows with >=3 cluster ptrs: %d' % len(cand))

# group consecutive candidates into records
groups = []
for c in cand:
    if groups and c - groups[-1][-1] <= 8:
        groups[-1].append(c)
    else:
        groups.append([c])
print('groups: %d' % len(groups))
for g in groups[:12]:
    bytepos = g[0] * 4
    fileoff = FILE_LO + bytepos
    vals = arr[g[0]:g[0] + 7]
    print('  file %#08x: %s' % (fileoff, ' '.join('%08x' % x for x in vals)))

# fine structure of the cluster: histogram by 4KB page within 0x1b00000-0x1c00000
vals = arr[incluster]
pages = np.bincount(((vals - LO) >> 12), minlength=256)
nz = np.nonzero(pages)[0]
print('--- cluster target pages (4KB) ---')
top = np.argsort(pages)[::-1][:10]
for p in top:
    if pages[p] == 0:
        break
    print('  %#010x: %d refs' % (LO + (p << 12), pages[p]))

# where do cluster pointers live in the file? (which regions reference them)
pos_bytes = idx * 4 + FILE_LO
zpages = np.bincount((pos_bytes >> 16), minlength=0x200)
print('--- where cluster-pointers are stored (64KB file zones) ---')
top = np.argsort(zpages)[::-1][:8]
for z in top:
    if zpages[z] == 0:
        break
    print('  file %#010x..: %d ptrs' % ((z << 16), zpages[z]))
