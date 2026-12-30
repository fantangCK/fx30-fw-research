"""Offline FX30 6.01 AP model audit for the ILCE-6700 pre-capture port."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sqlite3
import struct

MAP = Path(__file__).resolve().parents[1] / 'upstream/targets/fx30/patch.json'
STOCK = '72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883'
# Verified stock ELF only. First PT_LOAD has VA == offset for strings and
# .rela.dyn. Second PT_LOAD has VA == offset + 0x10000 for both tables.
BIAS = 0x10000
NAMES, COUNT = 0x4178920, 0x151f
DESCS, END = 0x4a48380, 0x4a6cfc8  # exclude sentinel
CELLS = 0x8220540
SHOW = (0x4ab, 0x4ac, 0x4ad, 0x1b3d, 0x1003, 0x1006, 0x15e, 0x153, 0x154, 0xd7b, 0xd7e, 0x666, 0x727, 0x6ef)


def decode(data, names, descriptors, relocations, start=NAMES):
    """Join by model ID, not by descriptor index. Not every name has storage."""
    pointers = {va: target for va, kind, target in relocations
                if start <= va < start + len(names) and kind == 1027}  # R_AARCH64_RELATIVE
    rows, types = {}, {}
    for index, (kind, key, length, ptr) in enumerate(struct.iter_unpack('<IIQQ', names)):
        if key != index or ptr != pointers.get(start + 24*key + 16) or ptr < 0 or length < 2:
            raise ValueError(f'invalid model name entry {index:#x}')
        raw = data[ptr:ptr+length]
        if len(raw) != length or raw[-1] or 0 in raw[:-1]:
            raise ValueError(f'invalid string length for {key:#x}')
        rows[key] = (raw[:-1].decode('ascii'), None)
        types[key] = kind
    previous = -1
    for key, kind, offset, width in struct.iter_unpack('<II16xQQ', descriptors):
        if key <= previous or types.get(key) != kind or not width:
            raise ValueError(f'invalid model descriptor {key:#x}')
        rows[key] = (rows[key][0], (CELLS + offset, width))
        previous = key
    return rows


def audit(data):
    target = json.loads(MAP.read_text(encoding='utf-8'))['target']
    if (target['firmware'] != '6.01' or len(data) != target['binary_size'] or
            hashlib.sha256(data).hexdigest() != STOCK or target['binary_sha256'] != STOCK):
        raise ValueError('expected the stock FX30 6.01 appFw.so')
    relas = struct.iter_unpack('<QQq', memoryview(data)[0xd2d0:0x158d838])
    rows = decode(data, data[NAMES-BIAS:NAMES-BIAS+COUNT*24], data[DESCS-BIAS:END-BIAS], relas)
    if rows[0xd7b] != ('input_status_key_tact_lock', (0x8362ae4, 8)) or \
            rows[0xd7e] != ('input_status_key_tact_cap', (0x8362b20, 8)):
        raise ValueError('FX30 shutter model mismatch')
    return rows


def verify_write_paths(db, data, rows):
    """Cross-check the still-record model publishers, not just similarly named strings."""
    obj = db.execute("SELECT obj FROM objects WHERE path='usr/lib/appFw.so' AND sha256=?", (STOCK,)).fetchone()
    if not obj:
        raise ValueError('unexpected AP symbol database')
    for key, name, cell, getter, sites in (
        (0x727, 'num_of_writing_buffer_images_pseudo', 0x8322434, 0x293c87c, (0x2dba108, 0x2dba68c)),
        (0x6ef, 'media_still_writing_state_pseudo', 0x83220bc, 0x293bfbc, (0x2dba14c, 0x2dba6d8)),
    ):
        setting = db.execute('SELECT name,cell_va,width FROM model_settings WHERE obj=? AND id=?',
                             (obj[0], key)).fetchone()
        if rows.get(key) != (name, (cell, 4)) or setting != (name, cell, 4):
            raise ValueError(f'AP descriptor mismatch: {name}')
        for site in sites:
            target = db.execute("SELECT target_off FROM direct_calls WHERE obj=? AND site_off=? AND method='BL'",
                                (obj[0], site)).fetchone()
            instruction, = struct.unpack_from('<I', data, site)
            if target != (getter,) or instruction != (0x94000000 | (((getter-site)//4) & 0x3ffffff)):
                raise ValueError(f'AP call mismatch: {site:#x}')


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('stock', type=Path)
    cli.add_argument('--symbols', type=Path, help='verify pseudo-media model and four still-record calls')
    args = cli.parse_args()
    data = args.stock.read_bytes()
    rows = audit(data)
    if args.symbols:
        db = sqlite3.connect(args.symbols.resolve().as_uri() + '?mode=ro', uri=True)
        try:
            verify_write_paths(db, data, rows)
        finally:
            db.close()
        print('Pseudo-media: both model cells and four AP calls verified')
    print(f'{len(rows)} names, {sum(cell is not None for _, cell in rows.values())} descriptors')
    for key in SHOW:
        name, cell = rows.get(key, ('<outside name table>', None))
        print(f'{key:#06x} {name}', f'VA={cell[0]:#x} bytes={cell[1]}' if cell else '-')
    hits = [name for name, _ in rows.values() if re.search(r'time_?shift|pre_?(capture|shoot|record)', name, re.I)]
    print('Timeshift / pre-capture model name matches:', hits)
    print('Model IDs are not portable. This does not test CP behavior.')


if __name__ == '__main__':
    try:
        main()
    except (OSError, KeyError, ValueError, struct.error, sqlite3.Error) as exc:
        raise SystemExit(f'AP audit failed: {exc}') from exc
