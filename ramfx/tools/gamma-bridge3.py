#!/usr/bin/env python3
# gamma-bridge3.py -- convert the image hit to guest physical address and
# probe the extent of the contiguous plaintext region.
import os, sys

HIT_VA = 0x7a621a0aa400          # host VA of file offset 0xce6400
REF_FILE = 0xce6400
CPAPP = '/root/fx30/fx30-qemu/runtime/analysis/menu-root/cp/cpapp-b.bin'

def find_qemu_pid():
    for pid in os.listdir('/proc'):
        if not pid.isdigit():
            continue
        try:
            with open('/proc/%s/cmdline' % pid, 'rb') as f:
                cl = f.read()
            if b'qemu-system' in cl and b'-m' in cl:
                return int(pid)
        except Exception:
            pass
    return None

pid = find_qemu_pid()
data = open(CPAPP, 'rb').read()

# find the maps region containing the hit
region = None
big = []
with open('/proc/%d/maps' % pid) as f:
    for line in f:
        parts = line.split()
        start, end = (int(x, 16) for x in parts[0].split('-'))
        size = end - start
        name = parts[-1] if len(parts) >= 6 else 'anon'
        if size > 0x40000000:
            big.append((start, end, size, name))
        if start <= HIT_VA < end:
            region = (start, end, size, name, parts[1] if len(parts) > 1 else '')
print('big regions (>1GB):')
for s, e, sz, n in big:
    print('  %#x-%#x  %d MB  %s' % (s, e, sz >> 20, n))
if region:
    s, e, sz, n, perm = region
    print('hit region: %#x-%#x %d MB %s perm %s' % (s, e, sz >> 20, n, perm))
    off_in_region = HIT_VA - s
    print('hit offset in region: %#x' % off_in_region)
    # qemu virt: RAM GPA base 0x40000000; region start = RAM base
    gpa = 0x40000000 + off_in_region
    print('=> guest physical of file 0xce6400: %#x' % gpa)
    print('=> image base guest physical (file 0): %#x' % (gpa - REF_FILE))

# probe boundary extent: verify more offsets across the whole plaintext zone
mem = os.open('/proc/%d/mem' % pid, os.O_RDONLY)
base_va = HIT_VA - REF_FILE  # host VA of file offset 0
def read_at(addr, n):
    try:
        os.lseek(mem, addr, os.SEEK_SET)
        return os.read(mem, n)
    except OSError:
        return b''
print('--- plaintext extent probe (file off: match?) ---')
for off in [0x20000, 0x100000, 0x500000, 0x900000, 0xa00000, 0xa90000, 0xb00000,
            0xc00000, 0xd00000, 0xe00000, 0xe80000, 0xec0000, 0xf00000, 0x1000000]:
    got = read_at(base_va + off, 64)
    want = data[off:off+64]
    print('  %#08x: %s' % (off, 'MATCH' if got == want else 'diff'))
os.close(mem)
