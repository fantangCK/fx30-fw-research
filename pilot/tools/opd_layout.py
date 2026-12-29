"""Verify a local FX30 6.01 CP baseline. No device access or live addresses."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

BASE = 0x108000
DIGEST = '2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247'


def inspect(data):
    if len(data) != 17220776 or hashlib.sha256(data).hexdigest() != DIGEST:
        raise ValueError('Unknown CP baseline; no layout selected')
    for va, signature in [(0x7b101a, 'f0b503af2de9000f89b0d7f808c042f0'),
                          (0x7b3544, '032812d04ef25012c0ebc000c0f21e12'),
                          (0x2b5432, 'd4e912234af25e30c0f2e7008af0b6f1')]:
        if data[va-BASE:va-BASE+16] != bytes.fromhex(signature):
            raise ValueError(f'Unexpected code at {va:#x}')
    result = []
    for banks, va in [('0/1', 0xc20d80), ('2/3', 0xc20e30)]:
        values = struct.unpack_from('<4Q', data, va-BASE+0x38)
        if values != (0, 0x2d08, 0x4390, 0x4ed8):
            raise ValueError(f'Unexpected offsets for banks {banks}')
        result.append(dict(banks=banks, offsets=dict(zip(
            ('4cmap', 'hmap', 'smap', 'ccout'), map(hex, values)))))
    return dict(static_only=True, active_bank=None, geometry=None, layouts=result)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(inspect(args.baseline.read_bytes()), indent=2))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
