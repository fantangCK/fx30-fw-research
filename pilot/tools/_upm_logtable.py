#!/usr/bin/env python3
# Scan Sony .so log-command tables: entries of 0x48 bytes =
#   char name[64]; u32 route; u32 cmd
# Usage: python3 _upm_logtable.py <file.so> [start_hex end_hex]
import struct, sys

PATH = sys.argv[1]
START = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0
END = int(sys.argv[3], 16) if len(sys.argv) > 3 else 1 << 60

d = open(PATH, "rb").read()

groups = {}
for phase in range(0x48):
    hits = []
    b = phase
    while b + 0x48 <= len(d):
        name_raw = d[b:b + 64]
        z = name_raw.find(b"\0")
        name = name_raw[:z] if z >= 0 else name_raw
        route, cmd = struct.unpack_from("<II", d, b + 0x40)
        if (route >> 24) in (0x80, 0x81, 0x82, 0x83) and (
            (not name) or all(32 <= c < 127 for c in name)
        ):
            hits.append((b, name, route, cmd))
        b += 0x48
    if len(hits) >= 3:
        groups[phase] = hits

for phase in sorted(groups):
    hits = groups[phase]
    print(f"### phase={phase:#x} count={len(hits)} range={hits[0][0]:#x}..{hits[-1][0]:#x}")
    for b, name, route, cmd in hits:
        if START <= b <= END:
            nm = name.decode() if name else ""
            print(f"  {b:#08x} {nm:<40s} route={route:#010x} cmd={cmd:#010x}")
