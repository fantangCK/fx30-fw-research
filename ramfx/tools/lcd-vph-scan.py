#!/usr/bin/env python3
"""FX30 cpapp-b.bin VPH/panel-color static analysis — stage 1: base detection + string xrefs.

Read-only offline analysis.  Methodology follows ZVE10-Plugin's extract_zve10_color_map.py
but targets the FX30 6.01 CP firmware (ARM32, unlike the aarch64 AP side).
"""
import struct
import sys

CP = '/root/fx30/fx30-qemu/runtime/analysis/menu-root/cp/cpapp-b.bin'

KEY_STRINGS = [
    'SendVDF_SetMonitorLut',
    'SendVDF_SetPanelColor ERR_FATAL',
    'SendVDF_SetPanelColorMode ERR_FATAL (LcdColorMode= %d)',
    'SendVDF_SetPanelOut',
    '[DISP]:RcvPrm SetPanelOut : LcdColorMode = 0x%02x',
    '%s() SET_LUT PARAM_ERR: PanelEvf %d',
    'CheckSetMonitorLutOn',
    'N3VDF26VdfDisplayCmdSetMonitorLutE',
    'N3VDF37VdfDisplayCmdSetPanelColorTemperatureE',
    'N3VDF19DevCmdSetMonitorLutE',
    'panel_color =  0x%x',
    'MonitorLutOn',
]


def load(path):
    with open(path, 'rb') as f:
        return f.read()


def u32(data, off):
    return struct.unpack_from('<I', data, off)[0]


def detect_base(data):
    """Vote-based base detection with bisect counting (fast)."""
    import bisect
    size = len(data)
    words = sorted(u32(data, off) for off in range(0, size - 4, 4))
    votes = {}
    for w in words:
        if w == 0 or w > 0x60000000:
            continue
        hi = w >> 16
        votes[hi] = votes.get(hi, 0) + 1
    top = sorted(votes.items(), key=lambda kv: -kv[1])[:8]
    out = []
    for hi16, _cnt in top:
        region = hi16 << 16
        for base in range(max(0, region - size), region + 1, 0x10000):
            lo, hi = base, base + size
            hits = bisect.bisect_left(words, hi) - bisect.bisect_left(words, lo)
            if hits > 300:
                out.append((hits, base))
    out.sort(reverse=True)
    dedup = []
    for hits, base in out:
        if not any(abs(base - b) < 0x200000 for _, b in dedup):
            dedup.append((hits, base))
    return dedup[:6]


def quick_vector_check(data):
    """Boot jump target 0x00108010: inspect file offsets 0x8010 and 0x108010."""
    for target in (0x8010, 0x108010):
        print('--- file offset %#x:' % target)
        for i in range(8):
            w = u32(data, target + i * 4)
            print('  +%#04x: %#010x' % (i * 4, w))


def find_strings(data):
    out = {}
    for s in KEY_STRINGS:
        needle = s.encode()
        off = data.find(needle)
        out[s] = off
    return out


def main():
    data = load(CP)
    print('cpapp-b.bin size %#x (%d bytes)' % (len(data), len(data)))
    quick_vector_check(data)
    print()
    offs = find_strings(data)
    for s, off in offs.items():
        print('%#10x  %s' % (off if off >= 0 else 0, s) if off >= 0 else '  MISSING  %s' % s)
    print()
    print('detecting base (coarse scan)...')
    best = detect_base(data)
    for hits, base in best:
        print('  base %#010x: %d interior pointers' % (base, hits))
    if not best:
        print('  no strong base candidate — needs manual analysis')


if __name__ == '__main__':
    sys.exit(main())
