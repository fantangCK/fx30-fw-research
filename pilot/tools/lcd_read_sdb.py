"""FX30 6.01 LCDCal read-only source snapshot. No device writes or key events."""
import argparse
from functools import partial
import hashlib
import json
import os
import struct
import time

from cp_read_sdb import read as cp_read
from rec_read_sdb import _read_verified, sample as rec_sample

# Ordered code-window hashes, not full firmware hashes. No dump is required.
AP_CODE = ((0x2939DAC, 20), (0x293B3DC, 20), (0x2934090, 20), (0x2932E70, 20),
           (0x2932E98, 20), (0x2C37550, 84), (0x2D8C348, 64), (0x2DEA558, 28), (0x39664F0, 10))
AP_HASH = '947a7dc8b34867cf5b50512fd186763e59ec0e5bf548b9881ce56f3b4884c46c'
CP_CODE = ((0x4FB230, 60), (0x4FBA98, 24), (0xB31E42, 98), (0xB31F42, 92),
           (0xB15850, 52), (0xB1C2A4, 68), (0xE38994, 36), (0x4FB2EC, 48),
           (0xB1AF94, 190), (0xB1C228, 124), (0xB1FAD6, 38),
           (0xB2DDFE, 14), (0xB1B7F2, 220), (0xB31692, 122),
           # Output 1: matrix, auxiliary and curve dispatch slots, then
           # matrix/curve callback code. Never access the MMIO targets.
           (0x1102E8C, 36), (0x1102F30, 48), (0x1102F78, 12),
           (0xB0A774, 162), (0xB0AC14, 186))
CP_HASH = '71156dedf90ae0b547f2c4399a1f29c7d34076c0f925e066d118a42857ef2537'
AP_CELLS = ((0x832097C, 4), (0x83219FC, 4), (0x831D77C, 4), (0x8230D84, 1), (0x8230D8C, 4))


# AP display models from the stock FX30 6.01 name/description tables.
# Each row: model ID, descriptor, cell, highest known enum, model name.
# Use numbered enum entries, not the order of VAL_* diagnostic strings:
# playback_status 1 is SINGLE, 2 is INDEX. No content buffers are read.
VIEW_FIELDS = (
    (0x0001, 0x4a483a8, 0x8220558, 3, 'screen_type_layout'),
    (0x0002, 0x4a483d0, 0x822056c, 3, 'screen_type_layout_detail'),
    (0x0003, 0x4a483f8, 0x8220580, 2, 'screen_type_apo'),
    (0x0004, 0x4a48420, 0x8220590, 2, 'screen_type_output_device'),
    (0x0005, 0x4a48448, 0x82205a0, 5, 'screen_type_kikilog'),
    (0x0006, 0x4a48470, 0x82205b4, 1, 'screen_type_exclusion'),
    (0x0009, 0x4a484e8, 0x82205e4, 3, 'screen_type_menu_open'),
    (0x001a, 0x4a48790, 0x8224714, 1, 'playback_preview_state'),
    (0x012c, 0x4a4ac70, 0x822a068, 4, 'playback_status'),
    (0x0142, 0x4a4afe0, 0x822ad98, 5, 'system_mode'),
    (0x0144, 0x4a4b030, 0x822adc0, 15, 'system_mode_option'),
    (0x0249, 0x4a4d088, 0x8230788, 1, 'playback_without_media'),
    (0x025b, 0x4a4d358, 0x82308a8, 1, 'playback_slideshow_status'),
    (0x025f, 0x4a4d3f8, 0x82308e8, 1, 'playback_error_content'),
    (0x0263, 0x4a4d498, 0x823092c, 1, 'playback_transition_state'),
    (0x02e4, 0x4a4e870, 0x82310e0, 1, 'hdmi_connect_state'),
    (0x0799, 0x4a58c08, 0x8322bb4, 4, 'content_info_content_type_for_exclusion'),
    (0x0d22, 0x4a5d4d8, 0x8347764, 2, 'display_output'),
    (0x1056, 0x4a63130, 0x8369880, 2, 'display_output_forced_state'),
)


def verify_view_fields(read):
    for key, desc, cell, _, name in VIEW_FIELDS:
        # The runtime binding at +16 is mutable; do not follow it.
        model, kind, offset, width = struct.unpack('<II16xQQ', read(desc, 40))
        if (model, kind, offset, width) != (key, 0, cell - 0x8220540, 4):
            raise RuntimeError(f'FX30 display model mismatch: {name}')


# Compare page-relative words +0x24..+0x4c against the stock image.
# Only the first five form the layout signature. A common UI layout (0)
# is distinct from physical monitor output (1). Other pages can share it.
LIVE_TRAITS = (0, 3, 0, 1, 1, 0, 158, 0, 0, 0, 0)
PHOTO_TRAITS = (2, 3, 1, 0, 2, 1, 157, 0, 0, 0, 1)


def view_candidate(v):
    """Conservative model hint, not a foreground pointer or permission to write."""
    if any(not 0 <= v.get(name, -1) <= limit for _, _, _, limit, name in VIEW_FIELDS):
        return 'unknown'
    if (v['hdmi_connect_state'] or v['display_output'] != 1 or v['display_output_forced_state'] or
            v['screen_type_exclusion'] or v['system_mode_option'] or v['playback_transition_state'] or v['playback_preview_state']):
        return 'unknown'
    layout = (v['screen_type_layout'], v['screen_type_layout_detail'], v['screen_type_apo'],
              v['screen_type_output_device'], v['screen_type_kikilog'])
    page = (v['screen_type_menu_open'], v['playback_status'], v['system_mode'])
    live = layout == LIVE_TRAITS[:5]
    if live and page == (0, 0, 2):
        return 'live_still'
    if live and page == (0, 0, 3):
        return 'live_movie'
    if (layout == PHOTO_TRAITS[:5] and page == (1, 1, 4) and
            v['content_info_content_type_for_exclusion'] == 0 and
            v['playback_without_media'] == v['playback_slideshow_status'] == v['playback_error_content'] == 1):
        return 'single_photo'
    return 'unknown'


def observe_view(read, between):
    def snapshot():
        return {name: struct.unpack('<I', read(cell, 4))[0] for _, _, cell, _, name in VIEW_FIELDS}
    first = snapshot()
    between()
    if first != snapshot():
        raise RuntimeError('unstable AP display models; wait for a steady view')
    return dict(candidate=view_candidate(first), models=first)


# FX30 6.01 appFw screen registry (stride 0x58). Only fixed image offsets
# are read. Do not follow a foreground object outside the appFw API range.
# ID, RTTI stem, presenter/controller factories, vtables, RTTI, factory hash.
SCREENS = (
    (0x00, 'scr0132_0001', 0x20ABE48, 0x1E86BE8, 0x440D420, 0x4589D28, 0x4408808, 0x4589A30,
     'ba9ee1f93f8cd4d128891aa382ce68a423b598d6bd123c22a2e36d4e633f29a3'),
    (0x20, 'scr7102_0001_still', 0x20AA74C, 0x1E99EA4, 0x440D300, 0x45EF9B8, 0x44087A8, 0x45EF6C0,
     '28ba0398e8849fa7064d22f02f1c2f6289c7588f851480a29e44ec46fac03fb6'),
    (0x23, 'scr7102_0002_still', 0x20C4CFC, 0x1E9BB60, 0x440EBC0, 0x45F1578, 0x4408FE8, 0x45F1280,
     '81aa2a3c7b045ba8926a6e7d294ed56cd482de5cfdf0e27de6749bddae7f0717'),
    (0x25, 'scr7102_0003_still', 0x20C4138, 0x1E9CE88, 0x440EB78, 0x45F27F8, 0x4408FD0, 0x45F2500,
     'c3fb8304cfcf381a893be9cd41c188d080a594daf2aa646ce18fa4a53f80c07c'),
)


def verify_screens(read):
    """Verify static registration, not the currently presented image."""
    def pointer(offset):
        return struct.unpack('<Q', read(offset, 8))[0]

    # MenuUI redirects the page-table GOT to its own copy. Verify two
    # independent image relocations, never dereference the manager object.
    base = pointer(0x4709040) - 0x788A370
    if base <= 0 or base % 4096 or pointer(0x47C76E8) != base + 0x44190A0:
        raise RuntimeError('FX30 screen table relocation mismatch')
    registered = []
    for sid, name, pf, cf, pv, cv, pr, cr, digest in SCREENS:
        if struct.unpack('<QQ', read(0x3D37850 + sid*0x58, 16)) != (base+pf, base+cf):
            raise RuntimeError(f'FX30 screen table mismatch: {name}')
        traits = struct.unpack('<12I', read(0x3D37850 + sid*0x58 + 32, 48))
        expected = LIVE_TRAITS if sid == 0 else PHOTO_TRAITS
        if traits != (sid, *expected):
            raise RuntimeError(f'FX30 screen traits mismatch: {name}')
        if (pointer(pv-8), pointer(cv-8)) != (base+pr, base+cr):
            raise RuntimeError(f'FX30 screen RTTI mismatch: {name}')
        if hashlib.sha256(read(pf, 40) + read(cf, 40)).hexdigest() != digest:
            raise RuntimeError(f'FX30 screen factory mismatch: {name}')
        registered.append({'id': sid, 'type': name})
    return registered


def verify(read, sections, expected):
    if hashlib.sha256(b''.join(read(a, n) for a, n in sections)).hexdigest() != expected:
        raise RuntimeError('FX30 6.01 firmware mismatch')


def _snapshot(ap, cp):
    model = tuple(int.from_bytes(ap(a, size), 'little') for a, size in AP_CELLS)
    devices = struct.unpack('<5I', cp(0x15862D0, 20))
    rows = []
    for i, output in enumerate(devices):
        descriptor = struct.unpack('<4I', cp(0x1D69B78 + i*0xA8, 16))
        stage = cp(0x1D9A344 + i*0xC4, 8)
        extra, = struct.unpack('<I', cp(0x1D9A708 + i*8, 4))
        rows.append((descriptor, output, stage, extra))
    if rows[0][2][4:] != bytes(4):
        raise RuntimeError('unknown LCD selector')

    def source(offset, size):
        address = 0x1D69EE8 + offset
        lead = address % 4
        block = cp(address - lead, (lead + size + 3) & ~3)
        return block[lead:lead+size]

    flags = source(0x82AC, 14)
    enable = source(0x53E6, 1)
    matrix = source(0x54D4, 22)
    auxiliary = source(0x54FA, 21)
    curves = source(0x552A, 0x142)
    if cp(0x1D9A344, 8) != rows[0][2]:
        raise RuntimeError('unstable LCD stage')
    return model, rows, flags, enable, matrix, auxiliary, curves


def observe(ap, cp, rec, wait):
    if rec() != 'STBY':
        raise RuntimeError('STBY required before sampling')
    first = _snapshot(ap, cp)
    wait()
    second = _snapshot(ap, cp)
    if rec() != 'STBY':
        raise RuntimeError('STBY required after sampling')
    if first != second:
        raise RuntimeError('unstable AP/CP sample; wait for a steady view')
    model, rows, flags, enable, matrix, auxiliary, raw = first
    mode, index, special, override, override_index = model
    if mode not in (1, 2) or index > 4 or override or override_index:
        raise RuntimeError('unknown brightness mode or override')
    descriptor, output, stage, extra = rows[0]
    if (output != 1 or extra not in (0, 2) or descriptor not in ((48, 48, 0, 0), (48, 48, 1, 1)) or
            stage[0] != 100 or any(row[1] != 3 for row in rows[1:])):
        raise RuntimeError('unknown display path')
    if (flags[0], enable[0], flags[1], flags[13]) != (1, 1, 1, 0):
        raise RuntimeError('unknown matrix or curve gate')
    # 49 uint16 samples per channel; each source block has a 0x70-byte stride.
    curves = [struct.unpack_from('<49H', raw, i*0x70) for i in range(3)]
    for curve in curves:
        if curve[0] or curve[-1] != 1280 or any(x > y for x, y in zip(curve, curve[1:])):
            raise RuntimeError('invalid LCD curve')
    # Same accepted signed/packed Q9 representations as calibration.h.
    coeffs = struct.unpack_from('<9h', matrix)
    for i, value in enumerate(coeffs):
        signed = ((value & 2047) ^ 1024) - 1024
        if not -1024 <= value <= 2047 or (i % 4 == 0 and signed < 128):
            raise RuntimeError('invalid LCD matrix')
    # Only the editor inputs, excluding state, padding and auxiliary stages.
    calibration = matrix[:18] + b''.join(struct.pack('<49H', *c) for c in curves)
    # Preserve the original A/M/H source digest including gaps, not route state.
    digest = hashlib.sha256(stage + flags + enable + matrix + raw).hexdigest()
    return dict(mode=mode, manual_index=index, manual_step=index-2 if mode == 1 else None,
                special=special, override=override, override_index=override_index,
                channel0_active=bool(descriptor[2]),
                outputs=[dict(descriptor=d, output=o, stage=s.hex(), extra=e) for d, o, s, e in rows],
                gates=[flags[0], enable[0], flags[1]], matrix_override=flags[13], level=matrix[21],
                calibration_digest=hashlib.sha256(calibration).hexdigest(),
                matrix=coeffs, alt_diag=struct.unpack_from('<3h', flags, 6),
                auxiliary=struct.unpack('<9H3B', auxiliary), curves=curves, source_digest=digest)


def sample(host, token, *, screens=False, view=False, view_only=False):
    cp = partial(cp_read, host, token)

    def collect(ap):
        verify(ap, AP_CODE, AP_HASH)
        result = {}

        def capture():
            if view_only:
                time.sleep(0.25)
                return
            verify(cp, CP_CODE, CP_HASH)
            result.update(observe(ap, cp, lambda: rec_sample(host, token)['state'], lambda: time.sleep(0.5)))

        if view or view_only:
            verify_view_fields(ap)
            result['ap_view'] = observe_view(ap, capture)
        else:
            capture()
        if screens:
            result['registered_screens'] = verify_screens(ap)
        return result

    # One appFw base for both snapshots; verify the ordered code windows above.
    return _read_verified(host, token, (), collect)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host', nargs='?', default='10.243.206.2')
    parser.add_argument('--curves', action='store_true', help='print all 3x49 source samples')
    parser.add_argument('--screens', action='store_true', help='verify static FX30 LCD screen registrations only')
    views = parser.add_mutually_exclusive_group()
    views.add_argument('--view', action='store_true', help='bracket the LCD sample with AP display models')
    views.add_argument('--view-only', action='store_true', help='only check AP display models, without CP reads')
    parser.add_argument('--scene', help='operator label, not detected HDMI/playback status')
    args = parser.parse_args()
    if args.curves and args.view_only:
        parser.error('--curves requires CP sampling; use --view instead of --view-only')
    token = os.getenv('SDB_TOKEN')
    if not token:
        parser.error('SDB_TOKEN required')
    try:
        result = sample(args.host, token, screens=args.screens, view=args.view, view_only=args.view_only)
    except (OSError, RuntimeError, ValueError, struct.error) as exc:
        parser.error(str(exc))
    if not args.curves:
        result.pop('curves', None)
    if args.scene:
        result['operator_scene'] = args.scene
    print(json.dumps(result, sort_keys=True))


if __name__ == '__main__':
    main()
