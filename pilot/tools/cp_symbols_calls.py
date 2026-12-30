"""Offline FX30 CP function and direct-call candidates (Capstone 5, little endian).

All TSV addresses are image VAs, with the ISA separate (no Thumb tag). Counts
are static call sites, not executions. An unwind range may start at a fragment,
a saved LR may be inside a function, and a call may target a veneer. No symbols,
function ends, indirect edges or tail calls are asserted. The flow root is the
first entry candidate reaching a site, not necessarily its enclosing function.
The weaker local_scan rows have a known candidate target but no proven flow
from a root; they contribute to incoming_sites, not flow_root_sites.
"""
import argparse
from collections import Counter, defaultdict, deque
import json
from pathlib import Path
import re
import struct

from capstone import CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB, Cs

from cp_symbols_tables import BASE, _exidx

THUMB, ARM = 1, 2
ISA = {THUMB: 'Thumb', ARM: 'ARM'}
# BL and BLX immediate have an operand beginning with '#'. Include conditional
# A32 and IT-predicated calls, but never misread BLS/BLT/BLE as BL.
COND = 'eq|ne|hs|lo|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al'
CALL = re.compile(rf'(blx?)(?:{COND})?')
BRANCH = re.compile(rf'b(?:{COND})?(?:\.w)?|cbn?z')
# Thumb push {...,lr}, push.w {...,lr}, str.w lr,[sp,#-4]!, ARM equivalents.
FRAME = re.compile(rb'(?=.\xb5|\x2d\xe9.[\x40-\x5f]|\x4d\xf8\x04\xed|..\x2d\xe9|\x04\xe0\x2d\xe5)', re.S)
TEXT = re.compile(rb'[\t\r\n -~]{8,}\x00|[\t\r\n -~]{24,}')
FILL = re.compile(rb'\x00{12,}|\xff{12,}')
AL = re.compile(rb'[\xe0-\xef]')
T_CONTEXT = re.compile(rb'\x70\x47|.\xbd|\xbd\xe8|.\xb5(?:.\xaf|\x6f\x46)|.[\xf0-\xf7].[\xd0-\xdf\xf0-\xff]', re.S)


def _thumb_boundary(data, i):
    # Within a linear stream every halfword below 0xe800 re-synchronizes the
    # next instruction. Reject odd-length runs of wide prefixes before a seed.
    j = i
    while j >= 2 and j > i - 64 and data[j-1] >= 0xe8:
        j -= 2
    return not (i-j) & 2


def _arm_context(data, i):
    # A32 AL density alone is misleading in Thumb VFP or STM-heavy runs.
    i &= ~3
    high = data[max(i-28, 0)+3:i+36:4]
    return len(AL.findall(high)) >= 5 and any(0xe0 <= h <= 0xe7 for h in high)


def _table(data, start, stride):
    """Conservatively bound PC-relative TBB/TBH by the first case body."""
    stop = min(len(data), start + stride * 1024)
    cases = set()
    i = start
    while i + stride <= stop:
        delta = data[i] if stride == 1 else struct.unpack_from('<H', data, i)[0]
        dest = start + 2 * delta
        if stride == 1 and not delta and i+1 == stop:
            # An odd-sized TBB is padded to the next halfword.
            break
        if dest < i + stride or dest >= len(data):
            return ()
        cases.add(dest)
        stop = min(stop, dest)
        i += stride
    return cases if ((i+1) & ~1) == min(cases, default=-1) else ()


def _seeds(data, blocked, tagged):
    roots = defaultdict(set)
    modes = {}
    for raw, label in tagged:
        i, mode = (raw & ~1)-BASE, THUMB if raw & 1 else ARM
        if not 0 <= i <= len(data)-2*mode or i % (2*mode) or modes.setdefault(i, mode) != mode:
            raise ValueError(f'Inconsistent tagged code pointer: {raw:#x}')
        blocked[i] = 0
        roots[i, mode].add(label)
    tables = [(run[0][0]-BASE, run[-1][0]+8-BASE, [(r[1]-BASE, r[3]) for r in run])
              for _, run in _exidx(data)]
    for begin, end, rows in tables:
        blocked[begin:end] = b'\1' * (end-begin)
        # Ranges are untagged. Use the table majority, overriding for local
        # A32 islands only with independent alignment and opcode evidence.
        arm_table = all(i % 4 == 0 for i, _ in rows) and sum(
            _arm_context(data, i) for i, _ in rows) > len(rows)//2
        for i, y in rows:
            # A run of Thumb BX LR stubs looks like the printable string
            # "pGpGpG...". Explicit region starts outrank that heuristic.
            blocked[i] = 0
            arm = (not i % 4 and data[i+3] in range(0xe0, 0xf0) and
                   _arm_context(data, i) and (data[i+2:i+4] == b'\x2d\xe9' or
                   len(AL.findall(data[i+3:i+96:4])) >= 13))
            mode = modes.get(i, ARM if arm_table or arm else THUMB)
            roots[i, mode].add('cantunwind' if y == 1 else 'unwind')
    # Include the CP reset stub and its straight-line continuation across
    # the PC write + inline relocation word, only when the signature matches.
    if data.startswith(bytes.fromhex('04109fe5041081e201f0a0e10c801000')):
        roots[0, ARM].add('reset')
        roots[16, ARM].add('reset_continuation')
    # The installed Pilot handler is entered by a non-link branch, not BL.
    if data[0x359002:0x359006] == bytes.fromhex('18f3d5b3') and data[0xa717b0:0xa717b4] == bytes.fromhex('30787e28'):
        roots[0xa717b0, THUMB].add('pilot_handler')
    for m in FRAME.finditer(data):
        i = m.start()
        if i & 1 or i+4 > len(data) or blocked[i]:
            continue
        lo, hi = struct.unpack_from('<HH', data, i)
        if modes.get(i) == THUMB:
            continue
        if not i % 4 and (hi == 0xe92d and lo & 0xe000 == 0x4000 or
                           (lo, hi) == (0xe004, 0xe52d)) and _arm_context(data, i):
            roots[i, ARM].add('save_lr')
        if not (lo >> 8 == 0xb5 or lo == 0xe92d and hi & 0xe000 == 0x4000 or
                (lo, hi) == (0xf84d, 0xed04)):
            continue
        if (i, THUMB) in roots:
            roots[i, THUMB].add('save_lr')
            continue
        if not _thumb_boundary(data, i) or _arm_context(data, i):
            continue
        frame = lo >> 8 == 0xb5 and (hi == 0x466f or 0xaf00 <= hi <= 0xaf07)
        # Avoid spawning walks from random B5 bytes in coefficient/pointer tables.
        # Outside the indexed code ranges demand evidence of a code island,
        # not a lone B5xx followed by a matching value in a numeric ramp.
        indexed = any(rows[0][0] <= i <= rows[-1][0] for _, _, rows in tables)
        if not indexed and not frame and len(data) > 512:
            window = data[max(0, i-256):i+256]
            if window.count(b'\x70\x47') + window.count(b'\x6f\x46') < 2:
                continue
        if frame or any(not v.start() % 2 for v in T_CONTEXT.finditer(data[i+2:i+130])):
            roots[i, THUMB].add('save_lr')
    return roots, sum(len(rows) for _, _, rows in tables)


def _walk(data, blocked, roots):
    """Multi-source recursive descent; decode reachable blocks only, once.

    A non-link branch extends the flow but never counts as a call. Unknown
    indirect transfers terminate blocks. Block ownership stops at other roots.
    """
    engines = {THUMB: Cs(CS_ARCH_ARM, CS_MODE_THUMB), ARM: Cs(CS_ARCH_ARM, CS_MODE_ARM)}
    n = len(data)
    seen = bytearray((n+1)//2)  # ISA at start, 3 at wide instruction's second half
    todo = deque((i, mode, i) for i, mode in sorted(roots))
    edges = []
    counts = Counter()
    while todo:
        off, mode, root = todo.popleft()
        md = engines[mode]
        while 0 <= off < n-1 and not seen[off//2] and not blocked[off]:
            # Small bounded slices avoid copying the remaining image per block.
            pos = off
            for va, size, op, args in md.disasm_lite(data[off:off+96], BASE+off):
                i = va-BASE
                if seen[i//2] or blocked[i] or (size == 4 and seen[i//2+1]):
                    break
                if i != root and (i, mode) in roots:
                    break
                if op in ('udf', 'bkpt', 'hvc', 'smc', 'hlt'):
                    break
                seen[i//2] = mode
                if size == 4:
                    seen[i//2+1] = 3
                pos = i + size
                if op.startswith('bl') and args.startswith('#'):
                    link = CALL.fullmatch(op)
                    if link:
                        dst = int(args[1:], 0) - BASE
                        target_mode = 3-mode if link[1] == 'blx' else mode
                        if not 0 <= dst <= n-2*target_mode or dst % (2*target_mode):
                            counts['outside_or_unaligned'] += 1
                        elif blocked[dst] or seen[dst//2] not in (0, target_mode):
                            counts['data_or_overlap'] += 1
                        else:
                            if (dst, target_mode) not in roots:
                                todo.append((dst, target_mode, dst))
                            roots[dst, target_mode].add('direct_call')
                            edges.append((i, mode, op, dst, target_mode, root))
                        continue
                if op[0] in 'bc' and '#' in args and BRANCH.fullmatch(op):
                    dst = int(args.rsplit('#', 1)[1], 0) - BASE
                    if 0 <= dst < n and not seen[dst//2] and (dst, mode) not in roots:
                        todo.append((dst, mode, root))
                    if op in ('b', 'b.w'):
                        break
                elif op in ('tbb', 'tbh'):
                    if args.startswith('[pc,'):
                        cases = _table(data, pos, 1 if op == 'tbb' else 2)
                        if cases:
                            end = min(cases)
                            blocked[pos:end] = b'\1' * (end-pos)
                        for dst in sorted(cases):
                            todo.append((dst, mode, root))
                    break
                elif (op in ('bx', 'bxj', 'eret', 'rfe') or
                      (op in ('pop', 'pop.w', 'ldm', 'ldm.w', 'ldmia', 'ldmdb') and 'pc}' in args) or
                      (args.startswith('pc,') and op in ('mov', 'mov.w', 'ldr', 'ldr.w', 'add', 'add.w', 'sub'))):
                    break
            else:
                if pos > off and pos-off >= 94:
                    off = pos
                    continue
            break
    return seen, edges, counts


def _supplement(data, blocked, seen, roots):
    """Scan gaps (including landing pads) without guessing enclosing functions.

    Regex on high bytes is a prefilter only. Require an independently decoded
    target root of the right ISA, nearby same-ISA code, an unclaimed instruction
    extent and Capstone's immediate form. Do not let scan-only hits seed others.
    """
    for mode, pattern in ((THUMB, rb'(?=[\xf0-\xf7][\xc0-\xff])'),
                          (ARM, rb'[\x0b\x1b\x2b\x3b\x4b\x5b\x6b\x7b\x8b\x9b\xab\xbb\xcb\xdb\xeb\xfa\xfb]')):
        md = Cs(CS_ARCH_ARM, CS_MODE_THUMB if mode == THUMB else CS_MODE_ARM)
        width = 2 * mode
        high = data[width-1::width]
        last = -4
        for match in re.finditer(pattern, high):
            i = match.start() * width
            k = i // 2
            if seen[k] or seen[k+1] or i < last + 4 or any(blocked[i:i+4]):
                continue
            if mode == THUMB:
                if not _thumb_boundary(data, i) or _arm_context(data, i):
                    continue
            elif not _arm_context(data, i):
                continue
            if seen[max(0, k-512):k+512].count(mode) < 8:
                continue
            ins = next(md.disasm_lite(data[i:i+4], BASE+i), None)
            if not ins or ins[1] != 4 or not ins[3].startswith('#'):
                continue
            call = CALL.fullmatch(ins[2])
            if not call:
                continue
            dst = int(ins[3][1:], 0) - BASE
            target_mode = 3-mode if call[1] == 'blx' else mode
            if (dst, target_mode) in roots and seen[dst//2] == target_mode:
                yield i, mode, ins[2], dst, target_mode, None
                last = i


def _hex(i):
    return f'0x{BASE+i:08x}'


def analyze(data: bytes, out: Path, *, tagged=()) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    blocked = bytearray(len(data))
    for pattern in (TEXT, FILL):
        for m in pattern.finditer(data):
            if pattern is TEXT and not re.search(rb'[A-Za-z]{3}', m[0]):
                continue
            blocked[m.start():m.end()] = b'\1' * len(m[0])
    roots, unwind_count = _seeds(data, blocked, tagged)
    seen, edges, counts = _walk(data, blocked, roots)
    edges.extend(_supplement(data, blocked, seen, roots))
    incoming, outgoing, scan_hits = Counter(), Counter(), Counter()
    with (out / 'calls_xrefs.tsv').open('w', encoding='utf-8', newline='') as f:
        f.write('status\tsite_va\tisa\tmnemonic\ttarget_va\ttarget_isa\tflow_root_va\tbytes_hex\tmethod\n')
        for i, mode, op, dst, target_mode, root in sorted(edges):
            if seen[dst//2] != target_mode:
                counts['undecoded_targets'] += 1
                continue
            incoming[dst, target_mode] += 1
            if root is None:
                method, source = 'local_scan', ''
                scan_hits[dst, target_mode] += 1
            else:
                method, source = 'flow', _hex(root)
                outgoing[root, mode] += 1
            counts[method + '_sites'] += 1
            counts[ISA[mode].lower() + ('_blx' if mode != target_mode else '_bl')] += 1
            f.write(f'candidate\t{_hex(i)}\t{ISA[mode]}\t{op}\t{_hex(dst)}\t{ISA[target_mode]}\t{source}\t{data[i:i+4].hex()}\t{method}\n')
    with (out / 'calls_functions.tsv').open('w', encoding='utf-8', newline='') as f:
        f.write('status\tcandidate_function_va\tisa\tevidence\tincoming_sites\tflow_root_sites\tincoming_local_scan\n')
        for key, evidence in sorted(roots.items()):
            i, mode = key
            if seen[i//2] != mode:
                continue
            counts[ISA[mode].lower() + '_candidates'] += 1
            f.write(f'candidate\t{_hex(i)}\t{ISA[mode]}\t{"+".join(sorted(evidence))}\t{incoming[key]}\t{outgoing[key]}\t{scan_hits[key]}\n')
    return {'candidate_functions': counts['arm_candidates'] + counts['thumb_candidates'],
            'direct_call_sites': sum(incoming.values()), 'distinct_targets': len(incoming),
            'unwind_records': unwind_count, **counts}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    print(json.dumps(analyze(args.image.read_bytes(), args.out), indent=2))
