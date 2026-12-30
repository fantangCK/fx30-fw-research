"""Read-only FX30 6.01 photo model observations. No shutter or write commands."""
import argparse
import hashlib
import json
import os
import struct
import time

from sdb_read import DEFAULT_HOST, cp_read, read_snapshot, read_verified, rec_sample

# Matches modules/precapture/still_ap.h. The UI and camera must remain in
# normal shooting mode. Values are model observations, never physical S1.
def _leaf(adrp, mov):
    return struct.pack('<5I', adrp, mov, 0x91150000, 0x8B010000, 0xD65F03C0)


FIELDS = {
    'mode': (0x292FE28, 0x822AD98, 4, _leaf(0xB002C780, 0xD2950B01)),
    'allowed': (0x292EF28, 0x8229BA0, 4, _leaf(0xD002C780, 0xD292CC01)),
    'user_af': (0x293D0C0, 0x83227DC, 4, struct.pack('<5I', 0xF002C700, 0x91150000,
                                                     0x91440800, 0x910A7000, 0xD65F03C0)),
    's2': (0x29300F8, 0x822AECC, 1, _leaf(0x9002C780, 0xD2953181)),
    'origin': (0x29300D0, 0x822AEB8, 4, _leaf(0x9002C780, 0xD2952F01)),
}


# FX30 6.01 current model values only, not backup or proposed menu cells.
# These describe the common still settings, not the format of each card slot.
PROFILE = {
    'mode': FIELDS['mode'], 'allowed': FIELDS['allowed'],
    'drive': (0x2935E68, 0x831EBD8, 4, bytes.fromhex('40c702f00000159100f8439100601a91c0035fd6')),
    'speed': (0x293AF54, 0x8321714, 4, bytes.fromhex('20c702d0000015910004449100500791c0035fd6')),
    'format': (0x2934630, 0x831D9FC, 4, bytes.fromhex('60c702900000159100f4439100f01291c0035fd6')),
    'raw_type': (0x2934658, 0x831DA10, 4, bytes.fromhex('60c702900000159100f4439100401391c0035fd6')),
    'af_w_shutter': (0x293755C, 0x831F7FC, 4, bytes.fromhex('40c702b00000159100fc439100f00a91c0035fd6')),
    'still_shutter': (0x29362A0, 0x831EDB4, 4, bytes.fromhex('40c702d00000159100f8439100d02191c0035fd6')),
    'anti_distortion': (0x29362C8, 0x831EDC4, 4, bytes.fromhex('40c702d00000159100f8439100102291c0035fd6')),
}


# Read only the model's 32-bit statistics, never image memory or CP.
# Do not infer pool occupancy, capacity in frames, or an exposure from these.
BUFFERS = {
    'mode': FIELDS['mode'], 'drive': PROFILE['drive'], 'speed': PROFILE['speed'],
    'user_af': FIELDS['user_af'], 's2': FIELDS['s2'],
    'raw_max': (0x293BB34, 0x8321EDC, 4, bytes.fromhex('20c702b0000015910004449100702691c0035fd6')),
    'raw_alloc': (0x293BB5C, 0x8321EEC, 4, bytes.fromhex('20c702b0000015910004449100b02691c0035fd6')),
    'raw_free_cp': (0x293BB84, 0x8321EFC, 4, bytes.fromhex('20c702b0000015910004449100f02691c0035fd6')),
    'raw_free_mp': (0x293BBAC, 0x8321F0C, 4, bytes.fromhex('20c702b0000015910004449100302791c0035fd6')),
    'raw_free': (0x293BBD4, 0x8321F1C, 4, bytes.fromhex('20c702b0000015910004449100702791c0035fd6')),
    'writing1': (0x293BEF4, 0x832206C, 4, bytes.fromhex('20c702b0000015910004449100b02c91c0035fd6')),
    'writing2': (0x293BF94, 0x83220AC, 4, bytes.fromhex('20c702b0000015910004449100b02d91c0035fd6')),
    'pending1': (0x293C82C, 0x8322414, 4, bytes.fromhex('20c70290000015910004449100503b91c0035fd6')),
    'pending2': (0x293C854, 0x8322424, 4, bytes.fromhex('20c70290000015910004449100903b91c0035fd6')),
    'pending_pseudo': (0x293C87C, 0x8322434, 4, bytes.fromhex('20c70290000015910004449100d03b91c0035fd6')),
    'writing_pseudo': (0x293BFBC, 0x83220BC, 4, bytes.fromhex('20c702b0000015910004449100f02d91c0035fd6')),
}


# appFw copies status and auxiliary information separately. Retain both
# words. Never decode the high word as the key level or as a source ID.
CONTACTS = {
    'mode': FIELDS['mode'],
    'lock': (0x2943100, 0x8362AE4, 8, bytes.fromhex('e0c602b0000015910008459100901691c0035fd6')),
    'cap': (0x2943178, 0x8362B20, 8, bytes.fromhex('e0c602b0000015910008459100801791c0035fd6')),
    'user_af': FIELDS['user_af'], 's2': FIELDS['s2'],
    'raw_alloc': BUFFERS['raw_alloc'], 'raw_free': BUFFERS['raw_free'],
}


def contacts(host, token):
    """Passive LOCK/CAP versus AF and S2. Not an edge or ownership signal."""
    state = rec_sample(host, token)['state']
    if state != 'STBY':
        return {'state': state}

    def collect(read):
        def get(key):
            _, cell, width, _ = CONTACTS[key]
            return int.from_bytes(read(cell, width), 'little')

        def pair(key):
            value = get(key)
            return value & 0xffffffff, value >> 32

        if get('mode') != 2:
            return {'state': 'NOT_STILL'}
        points = []
        for _ in range(6):
            begin = time.monotonic()
            lock, cap = pair('lock'), pair('cap')
            af, full = get('user_af'), get('s2')
            cap2, lock2 = pair('cap'), pair('lock')
            if max(af, full, lock[0], cap[0], lock2[0], cap2[0]) > 1:
                return {'state': 'UNKNOWN'}
            points.append(dict(begin=round(begin, 4), end=round(time.monotonic(), 4),
                               lock=lock if lock == lock2 else None,
                               cap=cap if cap == cap2 else None, user_af=af, s2=full))
        raw = get('raw_alloc'), get('raw_free')
        if get('mode') != 2:
            return {'state': 'NOT_STILL'}
        return dict(state='STABLE', points=points, raw=raw)

    data = read_verified(host, token, CONTACTS.values(), collect)
    return data if rec_sample(host, token)['state'] == 'STBY' else {'state': 'UNKNOWN'}


def buffers(host, token):
    """Agreement across two reads is not an atomic snapshot or a safe-to-write signal."""
    state = rec_sample(host, token)['state']
    if state != 'STBY':
        return {'state': state}
    data = read_snapshot(host, token, BUFFERS.values())
    fields = dict(zip(BUFFERS, data['first']))
    if (rec_sample(host, token)['state'] != 'STBY' or data['first'] != data['second'] or
            fields['speed'] > 3 or fields['drive'] > 16 or
            any(fields[k] > 1 for k in ('user_af', 's2', 'writing1', 'writing2', 'writing_pseudo'))):
        return dict(data, state='UNKNOWN')
    if fields['mode'] != 2 or fields['drive'] != 1:
        return dict(data, state='NOT_CONTINUOUS')
    return dict(data, state='STABLE', fields=fields)


def profile(host, token):
    """Read settings, not physical shutter levels or evidence of a frame source."""
    state = rec_sample(host, token)['state']
    if state != 'STBY':
        return {'state': state}
    data = read_snapshot(host, token, PROFILE.values())
    mode, allowed, drive, speed, fmt, raw, af, shutter, anti = data['first']
    if (rec_sample(host, token)['state'] != 'STBY' or data['first'] != data['second'] or
            allowed > 1 or drive > 16 or speed > 3 or fmt > 4 or raw > 5 or af > 1):
        return dict(data, state='UNKNOWN')
    if mode != 2:
        return dict(data, state='NOT_STILL')
    return dict(data, state='STILL' if allowed else 'BLOCKED',
                drive=('SINGLE', 'CONTINUOUS')[drive] if drive <= 1 else 'OTHER',
                speed=('Hi+', 'Hi', 'Mid', 'Lo')[speed] if drive == 1 else None,
                format=('RAW', 'RAW+JPEG', 'RAW+HEIF', 'JPEG', 'HEIF')[fmt],
                raw_type=('Uncompressed', 'Lossless', 'Lossless L', 'Lossless M',
                          'Lossless S', 'Compressed')[raw] if fmt <= 2 else None,
                af_w_shutter=('ON', 'OFF')[af],
                shutter='ELECTRONIC' if (shutter, anti) == (1, 2) else 'UNCONFIRMED')


# Fixed read-only observations for this project's FX30 CP (not a generic
# memory reader). Verify the installed receiver and the business code before
# dereferencing the corresponding plan/counter fields. No image addresses.
def _plan_code(read):
    if read(0x461002, 4) != bytes.fromhex('18f3d5b3'):
        raise RuntimeError('unexpected CP receiver')
    handler = b''.join(read(0xb797b0 + i, n) for i, n in ((0, 256), (256, 256), (512, 112)))
    if hashlib.sha256(handler).hexdigest() != 'ebe3924d894ef231e32f738b66aebb3b008350cc4a90470b9e24f48b5f247281':
        raise RuntimeError('unexpected CP handler')
    for addr, size, digest in (
        (0x821302, 10, '77aacce5b5cd3ba82401efc3a07a611af03fd5f3ae2a5b65773db1086b9fc0ce'),
        (0xa645d4, 42, '7884704335078d1e71bc53b6b700cf81a9f31c189d3ea6835acf9cdc914885b2'),
        (0xa63758, 82, '7518d7cb2e7b3e81654aa011269408e66769783786c7d3d7d06773e0442412ea'),
        (0xa637ca, 22, 'c7aae91243eda03616a8505d0c23f6e9b9edec09400766ae5fb8a845d82c586d'),
        (0xa65a06, 30, '15daa1a820582d3474a973b547f1ff9e6521ffec6580ddff446d0d9805ce590e'),
        (0x42ab9e, 44, '52b33b606732390d5932052e5268f6599a6b80147938ce1b902b380dcee44e24'),
        (0x42ab14, 12, '624514da323c3568244f8d17cdfd5cc198557af6de11eaec4a940ca48602685c'),
    ):
        if hashlib.sha256(read(addr, size)).hexdigest() != digest:
            raise RuntimeError('CP capture code mismatch')
    # Sequence accounting, descriptor construction, field copy and routing.
    route = ((0xa65a2a, 28), (0x42c70a, 26), (0x42860e, 62), (0xa63dbe, 12), (0xa63de4, 6),
             (0xa813d0, 24), (0xa818ce, 22), (0xa81b42, 12), (0xa81e20, 56), (0xa8102c, 10),
             (0xa6242a, 6), (0xa6248a, 12), (0xa40154, 30), (0x436980, 32), (0x4369f0, 34))
    actual = hashlib.sha256(b''.join(read(a, n) for a, n in route)).hexdigest()
    if actual != '57d55a1a8f8b6fc068da591a977ca81732f949828482039d17625eb92640a4bb':
        raise RuntimeError('CP route code mismatch')
    # CaptureStart resets the two counters. The shared callback tick can
    # also be written by live view; it is not a main-frame receipt.
    sites = (0x44d2c0, 0x42866a, 0x4286da, 0x4297ba, 0x429662, 0xa6399e)
    actual = hashlib.sha256(b''.join(read(a, 16) for a in sites)).hexdigest()
    if actual != '8759e43286c0e5da2ebaba737c1187436cf22e3d8f7e31378d582491d6f0aeea':
        raise RuntimeError('CP still accounting mismatch')


def capture_plan(host, token):
    """Compare two idle snapshots. Neither the mode nor a zero count implies exposure."""
    def read(addr, size):
        data = cp_read(host, token, addr, size)
        if len(data) != size:
            raise RuntimeError('short CP read')
        return data

    def quiet():
        p = profile(host, token)
        if p['state'] != 'STILL' or tuple(p['first']) != (2, 1, 1, 0, 1, 5, 0, 1, 2):
            return None
        snap = buffers(host, token)
        if snap['state'] != 'STABLE':
            return None
        f = snap['fields']
        if (any(f[k] for k in ('speed', 'user_af', 's2', 'writing1', 'writing2', 'pending1', 'pending2',
                               'pending_pseudo', 'writing_pseudo'))
                or not 0 < f['raw_max'] <= 4 * 65535 or f['raw_max'] % 4
                or f['raw_alloc'] != f['raw_free'] or f['raw_free_cp'] + f['raw_free_mp'] != f['raw_free']):
            return None
        return f

    def word(addr):
        return int.from_bytes(read(addr, 4), 'little')

    def idle():
        # No pointer chasing: even a different, valid-looking descriptor vetoes
        # this probe. +2 is the joint S2/RAW sequence count, not a frame count.
        return (read(0x154c110, 1) == bytes(1) and read(0x154c112, 2) == bytes(2)
                and word(0x12dadb4) == 0x12cfda4)

    before = quiet()
    if not before or rec_sample(host, token)['state'] != 'STBY':
        return {'state': 'UNKNOWN'}
    _plan_code(read)
    expected = tuple(before[k] for k in ('raw_alloc', 'raw_free_cp', 'raw_max'))
    first = None
    for _ in range(2):
        if (rec_sample(host, token)['state'] != 'STBY' or not idle()
                or struct.unpack('<III', read(0x154c0cc, 12)) != expected):
            return {'state': 'UNKNOWN'}
        row = dict(request=word(0x11f7058), cap_mode=word(0x11f706c), condition=word(0x11f7070),
                   pre_mode=word(0x12bd7d8), pre_max=word(0x12bd7e8), last_mode=word(0x1547868),
                   last_class=word(0x154783c), exposure_max=word(0x1547848),
                   last_seq=word(0x1547838), last_cont=word(0x1547844), last_exp=word(0x154784c),
                   callback_tick=word(0x155ab64),
                   flags=word(0x11f7028), plan_flags=word(0x12bd7dc), last_special=word(0x12bc9e8),
                   from_file=read(0x155d693, 1)[0] & 1, route_value=word(0x12cfdc0))
        if not idle() or (first is not None and first != row):
            return {'state': 'UNKNOWN'}
        first = row
    if before != quiet():
        return {'state': 'UNKNOWN'}
    return dict(state='STABLE', plan=first, fields=before)


def sample(host, token):
    data = read_snapshot(host, token, FIELDS.values())
    a, b = data['first'], data['second']
    mode, allowed, af, full, origin = a
    if a != b or max(allowed, af, full) > 1 or origin > 5:
        return dict(data, state='UNKNOWN')
    if mode != 2:
        state = 'NOT_STILL'
    elif full:
        state = 'USER_S2' if origin == 0 else 'OTHER_S2'
    elif not allowed:
        state = 'BLOCKED'
    else:
        state = 'USER_AF_ON' if af else 'USER_AF_OFF'
    return dict(data, state=state, fields=dict(zip(FIELDS, a)))


def s2_trace(host, token):
    """Keep raw observations, including isolated pulses. Never infer a user press."""
    _, cell, size, _ = FIELDS['s2']

    def collect(read):
        points = []
        for _ in range(12):
            value = read(cell, size)[0]
            points.append((round(time.monotonic(), 4), value))
            if value > 1:
                raise RuntimeError('invalid S2 value')
        return {'s2': points}

    return read_verified(host, token, FIELDS.values(), collect)


def s2_window(host, token, seconds):
    if not 1 <= seconds <= 45:
        raise ValueError('S2 window must be 1..45 seconds')
    deadline = time.monotonic() + seconds
    for i in range(60):
        if time.monotonic() >= deadline:
            return
        if i % 4 == 0:
            if rec_sample(host, token)['state'] != 'STBY':
                return
            guard = sample(host, token)
            if guard['state'] in ('UNKNOWN', 'NOT_STILL') or (not i and guard['state'] != 'USER_AF_OFF'):
                return
            if time.monotonic() >= deadline:
                return
        data = s2_trace(host, token)
        if i % 4 == 0:
            data['before'] = guard
        yield data


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('host', nargs='?', default=DEFAULT_HOST)
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument('--count', type=int, default=1)
    mode.add_argument('--buffers', action='store_true', help='double-read RAW counters and card writing status')
    mode.add_argument('--plan', action='store_true', help='compare idle Hi+ AP and CP plans (local CP handler only)')
    mode.add_argument('--profile', action='store_true', help='read common still settings once, while in standby')
    mode.add_argument('--contacts', type=int, metavar='N', help='read 1..15 guarded LOCK/CAP groups')
    mode.add_argument('--s2-seconds', type=int, metavar='N', help='raw S2 bursts for 1..45 seconds')
    args = ap.parse_args()
    token = os.environ.get('SDB_TOKEN')
    if not token or not 1 <= args.count <= 60:
        ap.error('SDB_TOKEN and a count in 1..60 are required')
    if args.contacts is not None:
        if not 1 <= args.contacts <= 15:
            ap.error('--contacts must be 1..15')
        for _ in range(args.contacts):
            data = contacts(args.host, token)
            print(json.dumps(data), flush=True)
            if data['state'] != 'STABLE':
                break
        return
    if args.profile or args.buffers or args.plan:
        probe = capture_plan if args.plan else profile if args.profile else buffers
        print(json.dumps(probe(args.host, token)))
        return
    if args.s2_seconds is not None:
        if not 1 <= args.s2_seconds <= 45:
            ap.error('--s2-seconds must be 1..45')
        for data in s2_window(args.host, token, args.s2_seconds):
            print(json.dumps(data), flush=True)
        return
    for i in range(args.count):
        if i:
            time.sleep(1)
        print(json.dumps(sample(args.host, token)), flush=True)


if __name__ == '__main__':
    main()
