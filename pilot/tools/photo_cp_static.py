"""Read-only FX30 6.01 still-capture audit. No camera, firmware execution or writes."""
import argparse
import hashlib
import json
import re
import struct
from pathlib import Path

from capstone import CS_ARCH_ARM, CS_MODE_THUMB, CS_OP_IMM, Cs

BASE = 0x108000
MAP = Path(__file__).resolve().parents[1] / 'upstream/targets/fx30/patch.json'
STOCK = '2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247'

# Independent call sites, NOT a temporal trace. Thumb VA, not file offsets.
CALLS = {
    'release': [(0x40c128, 0x40ba3c), (0xa38598, 0xa39c34), (0xa38742, 0xa39f2c),
                (0x461012, 0x4631fc), (0x462820, 0x4638c8), (0x462222, 0xa74940),
                (0xa74a06, 0xa75c4e), (0x427f7a, 0xa65a10), (0x4283a6, 0xa65a3a)],
    'S1 re-arbitration': [(0x46248c, 0xa76dc8), (0x4627ca, 0xa76dc8), (0xa76dd8, 0xa38e46),
                          (0x40c0aa, 0xa37e6e), (0xa37e96, 0xa3863e), (0xa3864c, 0xa37534),
                          (0xa386e8, 0xa377ea), (0xa386f2, 0x40b3bc)],
    'S2 sources': [(0x40bad2, 0x40b7c8), (0x40c028, 0x40b7c8), (0xa37c40, 0x40b7c8),
                   (0x40ba0c, 0xa3757a), (0x40b70c, 0xa3757a), (0x40bcd8, 0xa3757a),
                   (0xa37714, 0xa3757a), (0xa37c18, 0xa3757a)],
    'internal adjustment': [(0x48589e, 0x46d908), (0x46dae2, 0xa63bb2), (0x46dd70, 0x4b4e44)],
    'route source': [(0xa818e0, 0xa81b42), (0xa81b4a, 0xa81e20), (0xa6242a, 0xa8102c),
                     (0xa62492, 0xa40154), (0x42880c, 0xa63dfc), (0x42898a, 0xa63e2a)],
    'notifications': [(0xa6bb20, 0xa73df2), (0xa6be48, 0xa73df2), (0xa6a986, 0x4b3d84),
                      (0x428d4c, 0xa65a68), (0x428d86, 0x42c700), (0x429896, 0xa73df2),
                      (0x44669a, 0xa6f2fe), (0xa6f30e, 0x40e214), (0x4467fe, 0xa6be50),
                      (0x44680a, 0xa6bec4), (0xa6beac, 0x42a980), (0xa6bebc, 0xa73df2)],
    'reply starts': [(0x462c12, 0xa75c4e), (0x462c24, 0xa75c4e), (0x462c4c, 0xa75c4e)],
    'touch request': [(0x461e2a, 0xa76a96), (0x461e5c, 0xa76b24), (0x461e6a, 0xa76be8),
                      (0x462d32, 0xa76682), (0xa766a6, 0x463bd8)],
    'capture plan': [(0xa75da6, 0x821302), (0xa75dcc, 0xa63cd0), (0x427f3c, 0xa63dba),
                     (0x427fa2, 0xa63752), (0xa63774, 0x429b98), (0xa63a98, 0x429b98),
                     (0xa63aa0, 0xa64592), (0x46db0e, 0xa63cd0)],
    'RAW selector': [(0xa62450, 0xa618ce), (0xa62436, 0x4245c0), (0xa62e42, 0x4271b4),
                     (0x42720c, 0xa6da2c), (0x427274, 0x42c650), (0x427282, 0x42c6a4),
                     (0x42729c, 0xa6ac1c), (0x42ad74, 0x42c404), (0xa64af8, 0x42c404)],
    'RAW accounting': [(0x464222, 0x42aad0), (0x42ab28, 0x42ab6c), (0xa62e94, 0x42ab6c),
                       (0x43b510, 0x42ab6c), (0x42abc6, 0x461238), (0x42ab08, 0xa6ff04),
                       (0xa6ff28, 0x4b6680)],
    'capture IDs': [(0xa623f6, 0x428604), (0xa6246e, 0x6e1a82), (0x6e1cfe, 0x6f16be),
                    (0x4586d4, 0x6e1d18), (0xa6c338, 0x6e3b6e), (0x6e1f86, 0x238d04),
                    (0x6e3de0, 0x238d04)],
    'buffer requests': [(0xa62c38, 0xa64cb2), (0xa64d34, 0xa65606), (0xa65632, 0xa658cc),
                        (0x4275ae, 0xa64d5c), (0x427604, 0x457f18), (0x42763c, 0xa64dae),
                        (0xa64e2e, 0xa657a4), (0xa657e0, 0xa65998), (0xa6567a, 0xa658cc),
                        (0x42c19a, 0x42c280), (0x42c492, 0x42c4dc)],
    'RAW allocation': [(0x449d24, 0xa62dc4), (0xa62e5e, 0x42aef4), (0x42af3e, 0x42b4e4),
                       (0x42afd0, 0x457f18), (0x42b746, 0x4b46d8), (0x42ba7c, 0xa6fdfa),
                       (0x42bbea, 0xa6fdfa), (0x42827e, 0x42994c), (0x429778, 0xa73df2)],
    'development buffers': [(0x43a2ba, 0xa6e4f0), (0x43a2ee, 0xa6e940), (0x43a324, 0x457f18),
                            (0x43a39a, 0xa6ff4c), (0x43a3be, 0xa6ff4c), (0x43abb2, 0x43cc00)],
    'share and cleanup': [(0x4462ba, 0xa72db8), (0x44bbc8, 0xa72db8), (0xa72df2, 0xa6fdb4),
                          (0xa6fdde, 0x4b4be4), (0x446438, 0xa72e84), (0x44bd70, 0xa72e84),
                          (0xa72c60, 0xa6fdfa), (0x427880, 0xa6fdfa), (0xa6fe18, 0x4b4e44),
                          (0xa6febe, 0x4b54c8)],
}
# Distinguish a main read, asynchronous live view, development *from file*,
# shared RAW export and cleanup. These do not constitute a pre-capture API.
FLOW = {
    'b.w': [(0x43630c, 0x444b34), (0x435310, 0x444f7c), (0x43534a, 0x444f7c),
            (0x433c64, 0xa6a880), (0x433dd2, 0x438b54),
            (0x43402a, 0xa6c252), (0x4340fc, 0xa6c252)],
    'bl': [(0x444b5e, 0x444c3c), (0xa6a892, 0xa662d6), (0x438b70, 0x439728),
           (0x438b02, 0xa6fdb4), (0x43b4c6, 0x427860), (0xa6a4e6, 0x427860),
           (0xa6c678, 0x507118), (0xa6c682, 0x5078e0)],
    'blx': [(0xa6c48a, 0x5c0cc4)],
}
# Message -> event -> release handler -> S1 state update. Entries are halfword deltas.
RELEASE = [
    (0x300c, 0x4632d8, 0x4632fe, 0x100, 0x46221e, 0x462932),
    (0x300d, 0x46330e, 0x46330e, 0x101, 0x462480, 0x462932),
    (0x300e, 0x463314, 0x463314, 0x102, 0x46248a, 0x462920),
    (0x300f, 0x46331a, 0x463344, 0x104, 0x462538, 0x462920),
    (0x3010, 0x46334a, 0x463370, 0x103, 0x4624c0, 0x46292e),
]


def require(ok, label):
    if not ok:
        raise ValueError(label)


def compare(stock, pilot, spec):
    require(len(pilot) == len(stock) and hashlib.sha256(pilot).hexdigest() ==
            spec['target']['patched_sha256'], 'not the upstream Pilot CP image')
    cursor = 0
    for patch in sorted(spec['patches'], key=lambda p: p['offset']):
        start = patch['offset']
        before, after = (bytes.fromhex(patch[k]) for k in ('before', 'after'))
        end = start + len(before)
        require(cursor <= start < end <= len(stock) and len(before) == len(after)
                and stock[cursor:start] == pilot[cursor:start]
                and stock[start:end] == before and pilot[start:end] == after, patch['id'])
        print(f"{patch['id']}: matched {len(before)}-byte window")
        cursor = end
    require(stock[cursor:] == pilot[cursor:], 'unexpected changes after last window')
    print('Outside upstream windows: byte-identical')


def compare_a6700(stock, header):
    # Community v5.9.0 (e90bf2d9). Read only the original-byte requirements;
    # do not execute the header or import any replacement instructions.
    text = header.replace(b'\r\n', b'\n')
    require(hashlib.sha256(text).hexdigest() ==
            '1cb8e2e10f9b7d39473e16b408f359370e00215a821960add6912a58526d45ef',
            'expected v5.9.0 capture-hooks/cp_hooks_a6700.h')
    values = {key: int(value, 16) for key, value in re.findall(
        r'^#define\s+CP_HOOK_(\w+_(?:SITE|STOCK))\s+(0x[0-9a-fA-F]+)u', text.decode(), re.M)}
    sites = [key[:-5] for key in values if key.endswith('_SITE')]
    require(len(sites) == 9, 'incomplete CP requirements')
    matches = []
    for key in sites:
        pos = values[key + '_SITE'] - BASE
        require(0 <= pos <= len(stock) - 4, 'outside CP image')
        if stock[pos:pos+4] == values[key + '_STOCK'].to_bytes(4, 'little'):
            matches.append(key)
    print(f'ILCE-6700 v5.9.0 same-VA stock words: {len(matches)}/{len(sites)} match.')
    print('Comparison only; neither matching words nor UIPC establish portability.')


def audit(data):
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    md.detail = True

    def immediate(va, ops):
        ins = next(md.disasm(data[va-BASE:va-BASE+4], va, count=1), None)
        require(ins and ins.mnemonic in ops and ins.operands[-1].type == CS_OP_IMM,
                f'unexpected instruction at {va:#x}')
        return ins.operands[-1].imm

    def dest(table, index, width):
        pos = table - BASE + width * index
        return table + 2 * int.from_bytes(data[pos:pos+width], 'little')

    for msg, entry, site, event, handler, state in RELEASE:
        require(dest(0x463228, msg - 0x3000, 2) == entry
                and immediate(site, ('mov.w', 'movw')) == event
                and dest(0x462214, event - 0x100, 2) == handler
                and dest(0x46291a, event - 0x100, 1) == state, f'release table {msg:#x}')
        print(f'{msg:#x} -> {event:#x}: handler {handler:#x}, S1 branch {state:#x}')
    callback = immediate(0xa75c76, ('movw',)) | (immediate(0xa75c7a, ('movt',)) << 16)
    require(callback == 0x427f15, 'CaptureStart callback')
    require(dest(0x40bf90, 5, 2) == 0x40c0a2 and immediate(0x462570, ('b.w',)) == 0xa76dc8,
            'S1 completion / d005')
    # AP touch request, CP reply to the AP, and the internal reply handler
    # use overlapping numbers. Do not infer connectivity from 3011 alone.
    require(dest(0x463228, 0x11, 2) == 0x463376 and immediate(0x46338e, ('movs',)) == 7
            and dest(0x4615a2, 7, 2) == 0x4617f8 and dest(0x462aca, 14, 2) == 0x462d1c
            and immediate(0xa76690, ('movw',)) == 0x3011, 'touch scan dispatch')
    require(dest(0x463510, 0x11, 2) == 0x4635f2 and immediate(0x4635f2, ('movw',)) == 0x307
            and dest(0x462aca, 7, 2) == 0x462c06, 'internal 3011 reply')
    starts = {0x3011, 0x3013, 0x3014, 0x3032}
    prep = {0x3012, 0x301d, 0x3034, 0x3026, 0x3015}
    table = 0xcb37dc - BASE
    for _, req, _, reply in struct.iter_unpack('<4I', data[table:table + 313*16]):
        require(reply not in starts or (req == reply and req not in prep), 'unexpected start reply')
    require(all(dest(0x429bac, i, 1) == 0x429bce and dest(0x428686, i, 2) == 0x4286ca
                for i in (0, 1, 2)) and dest(0x4369f8, 1, 1) == 0x436a02, 'mode 1 dispatch')
    # This case still checks ExposureMax before selecting BurstCap.
    require(immediate(0x427216, ('cmp',)) == 33 and
            {i for i in range(34) if dest(0x427220, i, 1) == 0x427242} == {1, 2, 19, 26, 31, 32, 33},
            'RAW type: modes with an ExposureMax branch')
    # Per-branch allocation loop in DevIPParallel_Base, not a pool size.
    for site, values in ((0x43a2fc, (0x5056e,) + (0x50505,)*5), (0x43a30e, (2, 4, 4, 4, 4, 4))):
        table = ((site+4) & ~3) + immediate(site, ('addw',))
        require(struct.unpack_from('<6I', data, table-BASE) == values, 'development buffer table')
    # Reconstruct selected step tables from their TBB branches, not linear
    # disassembly. These are dispatch orders, not an inter-task event clock.
    def steps(fn):
        count = immediate(fn + 4, ('cmp',)) + 1
        require(0 < count <= 40 and data[fn+8-BASE:fn+12-BASE] == bytes.fromhex('dfe801f0'),
                f'unexpected TBB at {fn:#x}')
        return [immediate(dest(fn+12, i, 1), ('b.w',)) for i in range(count)]

    require(steps(0x434f78)[3] == 0xa6ba9e and steps(0x434fac)[3] == steps(0x434fe0)[4] == 0x4464c4,
            'first vs subsequent capture')
    for fn in (0x435f3c, 0x435f90, 0x435fe4, 0x43603c, 0x436108, 0x4361a0, 0x43626c,
               0x4362ac, 0x436320, 0x43639c, 0x436410, 0x43648c, 0x436554, 0x436688, 0x43675c):
        seq = steps(fn)
        require(seq.count(0xa6bcbc) == 1 and seq.count(0x444b34) == 1 and
                seq.index(0xa6bcbc) + 1 == seq.index(0xa6a94e) < seq.index(0x444b34),
                f'EndExposure / EndRawSequence / ReadEnd {fn:#x}')
    for fn in (0x433c20, 0x433c6c, 0x433cb4, 0x433d08, 0x433d50):
        seq = steps(fn)
        require(seq[1] == 0x44668c and seq[-3:] == [0xa6a9aa, 0xa6a990, 0xa6a880],
                f'AfterRead entry before development {fn:#x}')
        if fn in (0x433cb4, 0x433d50):
            require(1 < seq.index(0xa6c05c) < seq.index(0x4482b8), 'pre-review order')
    for va, value in ((0xa6bac8, 0x1000), (0xa6bde8, 0x1002), (0x429882, 0x1007),
                      (0xa6be5e, 0x1017), (0x436a02, 0x56ac), (0xa81e50, 0x38a4),
                      (0x428810, 0x5f60), (0x4289c2, 0x53f4)):
        require(immediate(va, ('mov.w', 'movw')) == value, f'notify or field at {va:#x}')
    print('Validated 3 start, 15 read and 5 AfterRead dispatch orders')
    for lo, hi, expected in ((0xa813d4, 0xa813de, 0x12cc500), (0xa8102c, 0xa81030, 0x12dad98),
                             (0x436986, 0x43698a, 0x155d620), (0x46db7e, 0x46db8e, 0x427f15), (0x821302, 0x821306, 0x11f6f38),
                             (0xa63dbe, 0xa63dc2, 0x12bc9d8), (0xa645d4, 0xa645dc, 0x12bd7d8),
                             (0x42ab9e, 0x42aba4, 0x154c0b0)):
        require(immediate(lo, ('movw',)) | (immediate(hi, ('movt',)) << 16) == expected,
                f'address at {lo:#x}')
    print('S1 re-arbitration, 313 transition rows, capture plan and mode 1 tables verified')
    for name, edges in CALLS.items():
        for site, target in edges:
            require(immediate(site, ('bl',)) == target, f'{name}: call at {site:#x}')
        print(f'{name}: {len(edges)} direct calls verified')
    for op, edges in FLOW.items():
        for site, target in edges:
            require(immediate(site, (op,)) == target, f'flow: {op} at {site:#x}')
    print(f'Read/develop/export: {sum(map(len, FLOW.values()))} calls or tail branches verified')
    print('Static anchors only; no exposure, buffer ownership or output verified.')


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('stock', type=Path)
    cli.add_argument('--pilot', type=Path, help='optional local upstream-patched CP for comparison')
    cli.add_argument('--a6700-header', type=Path, help='optional community v5.9.0 CP header')
    args = cli.parse_args()
    spec = json.loads(MAP.read_text(encoding='utf-8'))['cp']['patch']
    target = spec['target']
    data = args.stock.read_bytes()
    require(target['firmware'] == '6.01' and target['component'] == 'cpapp-b.bin'
            and len(data) == target['size_bytes'] and hashlib.sha256(data).hexdigest()
            == target['sha256'] == STOCK, 'expected stock FX30 6.01 cpapp-b.bin')
    print('Stock SHA-256:', STOCK)
    if args.pilot:
        compare(data, args.pilot.read_bytes(), spec)
    if args.a6700_header:
        compare_a6700(data, args.a6700_header.read_bytes())
    audit(data)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError) as exc:
        raise SystemExit(f'CP audit failed: {exc}') from exc
