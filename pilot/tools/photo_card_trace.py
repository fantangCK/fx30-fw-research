"""Offline FX30 PRETRACE v1/v2/v3/v4 reader.

This reports controller observations only. It never treats AP/CP counters as
file or frame receipts.
"""
import argparse
import json
import re
from pathlib import Path


def sessions(lines):
    current = None
    for raw in lines:
        line = raw.strip()
        if not line:
            continue
        if line.startswith('PRETRACE BEGIN '):
            if current is not None:
                yield describe(current)
            current = [line]
        elif current is not None:
            current.append(line)
            if line.startswith('END '):
                yield describe(current)
                current = None
    if current is not None:
        yield describe(current)


def describe(lines):
    header = re.fullmatch(r'PRETRACE BEGIN start_us=(\d+) v=([1234])', lines[0])
    if not header:
        raise ValueError('unknown PRETRACE header')
    start, version = map(int, header.groups())
    out = dict(version=version, start_us=start, closed=False, half_us=None,
               full_us=[], released_us=[], full_B=0, full_Q=0,
               pseudo_peak=None, pseudo_busy=False, raw_before_full=[],
               sequences=[], gaps=None, dropped=None)
    out['presses'] = []
    if version >= 3:
        out.update(rec=[], drain=None)
    if version == 4:
        out['isolated'] = []
    mask = last = points = 0
    segment = active = None
    def new_segment(seq, cont, exp):
        nonlocal segment
        if (not segment or seq != segment['seq'] or cont < segment['last'][1]
                or exp < segment['last'][2]):
            segment = dict(seq=seq, first=[last, cont, exp], B=0, Q=0)
            if version >= 3:
                segment['press'] = len(out['presses'])
            out['sequences'].append(segment)
        return segment

    for line in lines[1:]:
        fields = line.split()
        if not fields or len(fields) < 2 or not fields[1].isdigit() or int(fields[1]) < last:
            raise ValueError('invalid or decreasing time')
        tag, at = fields[0], int(fields[1])
        last = at
        if tag == 'KEY':
            match = re.fullmatch(r'KEY \d+ (FULL|HALF|RELEASE) LOCK=([01]) CAP=([01])', line)
            if not match:
                raise ValueError('invalid key')
            level = int(match[2]) * 16 + int(match[3]) * 32
            if match[1] != ('FULL' if level & 32 else 'HALF' if level else 'RELEASE'):
                raise ValueError('key mismatch')
            if level == 16 and out['half_us'] is None and not out['full_us']:
                out['half_us'] = at
            if level & 32 and not mask & 32:
                out['full_us'].append(at)
                active = dict(index=len(out['presses']) + 1, full_us=at,
                              up_us=None, held_us=None, B=0, Q=0,
                              unsync_peak_delta=None)
                out['presses'].append(active)
            if not level:
                out['released_us'].append(at)
                if active is not None and active['up_us'] is None:
                    active['up_us'] = at
                    active['held_us'] = at - active['full_us']
            if active is not None and not level and active['up_us'] is None:
                active['up_us'] = at
                active['held_us'] = at - active['full_us']
            if active is not None and level == 16 and active['up_us'] is None:
                active['up_us'] = at
                active['held_us'] = at - active['full_us']
            mask = level
            segment = None
        elif tag == 'P':
            if version not in (2, 3, 4) or len(fields) != 4 or not fields[2].isdigit() or fields[3] not in ('0', '1'):
                raise ValueError('invalid pseudo-media row')
            out['pseudo_peak'] = max(out['pseudo_peak'] or 0, int(fields[2]))
            out['pseudo_busy'] |= fields[3] == '1'
        elif tag in ('B', 'Q'):
            if tag == 'B':
                if len(fields) != 20 or any(not x.isdigit() for x in fields[2:12] + fields[15:]) or any(
                        not re.fullmatch(r'\d+/\d+/[01]', x) for x in fields[12:15]):
                    raise ValueError('invalid B row')
                keys, seq, _, cont, exp = map(int, fields[2:7])
                points += 1
                if mask == 16 and not out['full_us']:
                    pair = [int(fields[15]), int(fields[16])]
                    if not out['raw_before_full'] or out['raw_before_full'][-1][1:] != pair:
                        out['raw_before_full'].append([at, *pair])
            else:
                if version not in (2, 3, 4) or len(fields) != 6 or any(not x.isdigit() for x in fields[2:]):
                    raise ValueError('invalid Q row')
                keys, seq, cont, exp = map(int, fields[2:])
            if keys != mask:
                raise ValueError('sample disagrees with key history')
            if not mask & 32:
                continue
            out['full_' + tag] += 1
            if active is not None:
                active[tag] += 1
            seg = new_segment(seq, cont, exp)
            seg['last'] = [at, cont, exp]
            seg[tag] += 1
        elif tag == 'UNSYNC':
            if version >= 3:
                if len(fields) != 10 or any(not x.isdigit() for x in fields[2:]):
                    raise ValueError('invalid v3 unsync row')
                raw = list(map(int, fields[2:]))
                if active is not None:
                    delta = raw[0] - raw[1]
                    active['unsync_peak_delta'] = max(active['unsync_peak_delta'] or delta, delta)
            else:
                m = re.fullmatch(r'UNSYNC \d+ raw=(\d+)/(\d+) pending=(\d+)/(\d+) write=(\d+)/(\d+) encode=(\d+) db=(\d+)', line)
                if not m:
                    raise ValueError('invalid unsync row')
                if active is not None:
                    raw = list(map(int, m.groups()))
                    delta = raw[0] - raw[1]
                    active['unsync_peak_delta'] = max(active['unsync_peak_delta'] or delta, delta)
        elif tag == 'X':
            rec = out.get('rec') or [{}]
            if (version != 4 or len(fields) != 5 or rec[-1].get('reason') != 'RANGE'
                    or rec[-1].get('index') != 8 or rec[-1].get('passes') != [[2,0,1,1]] * 2
                    or any(not x.isdigit() or int(x) > 0xffffffff for x in fields[2:])):
                raise ValueError('invalid isolated counters')
            out['isolated'].append(list(map(int, fields[1:])))
        elif tag == 'REC':
            if version < 3 or len(fields) != 13 or not all(x.isdigit() for x in fields[4:]):
                raise ValueError('invalid REC row')
            item = dict(us=at, site=fields[2], reason=fields[3], index=int(fields[4]),
                        passes=[list(map(int, fields[5:9])), list(map(int, fields[9:13]))])
            out['rec'].append(item)
        elif tag == 'DRAIN':
            if version < 3 or len(fields) != 7 or not all(x.isdigit() for x in fields[2:]):
                raise ValueError('invalid DRAIN row')
            us, idle, cap, alloc, cp, mp = map(int, fields[1:])
            # fx_photo_quiet: alloc is cumulative, not instantaneous occupancy.
            if (idle > us or us - idle < 600000 or cp + mp != alloc or alloc > 0xffffffff
                    or not cap or cap % 4 or cap > 4 * 65535):
                raise ValueError('invalid DRAIN row')
            out['drain'] = dict(us=us, idle_us=idle, capacity=cap, alloc=alloc, cp=cp, mp=mp)
        elif tag == 'END':
            m = re.fullmatch(r'END \d+ full=(\d+) B=(\d+) gaps=(\d+) dropped=(\d+)', line)
            if not m:
                raise ValueError('invalid footer')
            full, count, out['gaps'], out['dropped'] = map(int, m.groups())
            out['closed'] = bool(not mask and out['released_us'] and not out['dropped'] and
                                 full == len(out['full_us']) and count == points and (version < 3 or out['drain'] is not None))
        elif tag not in ('A', 'GAP', 'GAP_B', 'GAP_P', 'GAP_U', 'PROFILE'):
            raise ValueError('unknown PRETRACE row')
    return out


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('log', type=Path)
    args = cli.parse_args()
    try:
        with args.log.open(encoding='ascii') as src:
            reports = list(sessions(src))
        if not reports:
            cli.error('no PRETRACE sessions')
        print(json.dumps(reports, indent=2))
    except (OSError, ValueError) as error:
        cli.error(str(error))
