"""Offline FX30 cpapp-b string evidence, never a symbol table (requires Capstone 5).

Usage: python -B cp_symbols_names.py cpapp-b.bin OUTPUT_DIRECTORY
All addresses are even instruction VAs or exact data VAs, not file offsets.
An xref identifies a possible instruction, not proof it executes. A name can
refer to a callee, task or class instead of the containing function. Only
names_candidates.tsv suggests associations; no name is inferred from a path.
"""
from bisect import bisect_right
from collections import Counter, defaultdict
from functools import lru_cache
from pathlib import Path
import argparse
import json
import re
import struct

from capstone import CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB, Cs

BASE = 0x108000
TEXT = re.compile(rb'[\t\r\n\x20-\x7e]{4,}\x00')
SOURCE = re.compile(r'(?<![\w.])(?:[A-Za-z]:)?[\w./\\+-]+\.(?:cpp|cxx|cc|c|hpp|hxx|hh|h|inl|inc|s|asm)\b', re.I)
IDENT = r'[A-Za-z_]\w*'
QUAL = re.compile(r'(?<![\w%])(?:' + IDENT + r'::)+~?' + IDENT + r'\b')
CALL = re.compile(r'(?<![\w:%])(~?' + IDENT + r')\s*\(')
PREFIX = re.compile(r'^(?:\[[^\]]{1,32}\]\s*)*(' + IDENT + r')\s*:(?!:)')
LOG = re.compile(r'%[-+ #0-9.*lhz]*[cdiuoxXpsf]|\b(?:err(?:or)?|fail(?:ed|ure)?|assert|warn(?:ing)?|fatal)\b|^\[\w+\]', re.I)
STOP = set('if while return else for switch case sizeof void bool int char unsigned float long '
           'true false null this class struct static const error err warning failed assert '
           'line file function func status debug info unknown default width height size code maximum '
           'minimum parameter value length bit buf data type address result count number'.split())


def classify(text):
    """Return kind, possible spelling, source path. Preserve literal evidence separately."""
    s = text.strip()
    src = SOURCE.search(s)
    path = src.group() if src else ''
    if s == path:
        return 'source', '', path
    # Strip simple C++ template arguments for matching only, not from the evidence.
    flat = s
    for _ in range(4):
        if '<' not in flat:
            break
        flat = re.sub(r'<[^<>\n]*>', '', flat)
    for m in QUAL.finditer(flat):
        if flat[m.end():].lstrip().startswith('('):
            return 'signature', m.group(), path
    m = QUAL.search(flat)
    if m and not m.group().split('::')[-1].isupper():
        return 'qualified_log', m.group(), path
    m = re.match(r'^(?:[A-Z]{2,5}:\s+)?(' + IDENT + r'):([A-Z]\w*[a-z]\w*)\b', s)
    if m:
        return 'module_log', m[2], path
    for m in CALL.finditer(flat):
        if m[1].lower() not in STOP and len(m[1]) >= 3:
            return 'call_text', m[1], path
    m = PREFIX.match(s)
    if m and len(m[1]) >= 5 and not m[1].isupper() and m[1].lower() not in STOP:
        return 'log_prefix', m[1], path
    if path:
        return 'source', '', path
    if LOG.search(s):
        return 'log', '', ''
    if (re.fullmatch(IDENT, s) and not s.isupper() and s.lower() not in STOP
            and not re.match(r'^(?:N\d|_Z|[A-Z]\d+[A-Z])', s)
            and ('_' in s or re.search('[a-z][A-Z]', s) or re.fullmatch('[A-Z][a-z]{4,}', s))):
        return 'identifier', s, ''
    return None


def _scan(data):
    """Scan both alignments independently. No assumed code/data section ranges."""
    size = len(data)
    starts = {'Thumb': {}, 'ARM': {}}
    calls = {'Thumb': set(), 'ARM': set()}
    refs, halves, pointers = [], defaultdict(list), []
    word = struct.Struct('<I').unpack_from
    half = struct.Struct('<H').unpack_from

    def add(mode, site, reg, kind, target, extra=None):
        if reg not in (13, 15) and BASE <= target < BASE + size:
            refs.append((site, mode, reg, kind, target - BASE, extra))

    def literal(mode, site, reg, slot):
        if 0 <= slot <= size - 4 and not slot % 4:
            add(mode, site, reg, 'ldr_literal', word(data, slot)[0], slot)

    def mov(mode, pos, reg, high, imm, cond=14):
        if reg in (13, 15):
            return
        key = mode, reg, cond
        if not high:
            halves[key].append((pos, imm))
            return
        if not BASE >> 16 <= imm <= (BASE + size) >> 16:
            return
        for lo, val in reversed(halves[key]):
            if pos - lo > 48:
                break
            if pos >= lo + 4:
                add(mode, lo, reg, 'movw_movt', (imm << 16) | val, pos)
                break

    # T16/T32: the byte filter includes the high byte of each first halfword.
    for m in re.finditer(rb'[\x48-\x4f\xa0-\xa7\xb5\xe9\xf0-\xf8]', data):
        i = m.start() - 1
        if i & 1:
            continue
        h = half(data, i)[0]
        pc = (i + 4) & ~3
        if h < 0x5000:
            literal('Thumb', i, (h >> 8) & 7, pc + 4 * (h & 255))
        elif h < 0xa800:
            add('Thumb', i, (h >> 8) & 7, 'adr16', BASE + pc + 4 * (h & 255))
        elif h >> 8 == 0xb5:
            starts['Thumb'][i] = 2
        elif i + 4 <= size:
            k = half(data, i + 2)[0]
            if h == 0xe92d and k & 0xe000 == 0x4000:
                starts['Thumb'][i] = 4
            elif h in (0xf8df, 0xf85f):
                literal('Thumb', i, k >> 12, pc + (1 if h == 0xf8df else -1) * (k & 4095))
            elif h & 0xf800 == 0xf000 and (k & 0xd000 == 0xd000 or k & 0xd001 == 0xc000):
                s = (h >> 10) & 1
                off = ((~(k >> 13 ^ s) & 1) << 23) | ((~(k >> 11 ^ s) & 1) << 22)
                off += ((h & 1023) << 12) + ((k & 2047) << 1) - (s << 24)
                if k & 0x1000:  # BL vs BLX immediate
                    calls['Thumb'].add(i + 4 + off)
                else:
                    calls['ARM'].add(pc + off)
            elif not k & 0x8000:
                imm = ((h & 0x400) << 1) | ((k >> 4) & 0x700) | (k & 255)
                reg = (k >> 8) & 15
                if h & 0xfb70 == 0xf240:
                    mov('Thumb', i, reg, h & 0x80, ((h & 15) << 12) | imm)
                elif h & 0xfbff in (0xf20f, 0xf2af):
                    add('Thumb', i, reg, 'adr32', BASE + pc + (-imm if h & 0x80 else imm))

    for n, (w,) in enumerate(struct.iter_unpack('<I', memoryview(data)[:size & ~3])):
        i = n * 4
        if BASE <= w < BASE + size:
            pointers.append((i, w - BASE))
        cond = w >> 28
        if cond == 15:
            if w & 0xfe000000 == 0xfa000000:  # A32 BLX immediate
                off = (((w & 0xffffff) ^ 0x800000) - 0x800000) * 4
                calls['Thumb'].add(i + 8 + off + ((w >> 23) & 2))
            continue
        reg = (w >> 12) & 15
        if w & 0xffffe000 == 0xe92d4000 or w == 0xe52de004:
            starts['ARM'][i] = 4
        elif w & 0x0f000000 == 0x0b000000:
            calls['ARM'].add(i + 8 + (((w & 0xffffff) ^ 0x800000) - 0x800000) * 4)
        elif w & 0x0f7f0000 == 0x051f0000:
            literal('ARM', i, reg, i + 8 + (1 if w & 0x800000 else -1) * (w & 4095))
        elif w & 0x0fb00000 == 0x03000000:
            mov('ARM', i, reg, w & 0x400000, ((w >> 4) & 0xf000) | (w & 4095), cond)
        elif w & 0x0fff0000 in (0x028f0000, 0x024f0000):
            r = (w >> 7) & 30
            imm = (((w & 255) >> r) | ((w & 255) << (32 - r))) & 0xffffffff
            add('ARM', i, reg, 'adr', (BASE + i + 8 + (imm if w & 0x800000 else -imm)) & 0xffffffff)
    return starts, calls, refs, pointers


def _hex(offset):
    return '' if offset is None else f'0x{BASE + offset:08x}'


def _write(path, header, rows):
    with path.open('w', encoding='utf-8', newline='') as f:
        f.write(header.replace(' ', '\t') + '\n')
        for row in rows:
            f.write('\t'.join(str(v).replace('\t', r'\t').replace('\r', r'\r').replace('\n', r'\n')
                              for v in row) + '\n')


def analyze(data: bytes, out: Path) -> dict:
    """Index a flat little-endian CP image at 0x108000. Return integer counts."""
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    starts, calls, refs, pointers = _scan(data)
    modes = {'Thumb': Cs(CS_ARCH_ARM, CS_MODE_THUMB), 'ARM': Cs(CS_ARCH_ARM, CS_MODE_ARM)}
    for md in modes.values():
        md.detail = True
    text_ranges = {m.start(): m.end() - 1 for m in TEXT.finditer(data)}
    offsets = sorted(text_ranges)
    strings = {}

    def containing(i):
        n = bisect_right(offsets, i) - 1
        if n >= 0 and i < text_ranges[offsets[n]]:
            return offsets[n]
        return None

    def index(i, suffix=False):
        if i in strings:
            return True
        p = containing(i)
        if p is None or (not suffix and p != i):
            return False
        end = text_ranges[p]
        if end - i < 4:
            return False
        text = data[i:end].decode('ascii')
        info = classify(text)
        if info:
            strings[i] = (*info, text)
        return bool(info)

    for i in offsets:
        index(i)
    # Reject Thumb-2 second halfwords mistaken for starts whenever an actual
    # instruction stream can be established from a nearby push/frame setup.
    entries = {}
    for mode, found in starts.items():
        entries[mode] = {}
        for p, length in found.items():
            q = p + length
            if mode == 'Thumb':
                frame = q + 2 <= len(data) and data[q + 1] == 0xaf
            else:
                frame = data[q + 2:q + 4] == b'\x8d\xe2' or data[q:q+4] == b'\x0d\xb0\xa0\xe1'
            if (frame or p in calls[mode]) and containing(p) is None:
                entries[mode][p] = 'push+bl+frame' if frame and p in calls[mode] else ('push+frame' if frame else 'push+bl')
    ordered = {mode: sorted(d) for mode, d in entries.items()}

    @lru_cache(maxsize=256)
    def boundaries(mode, pos, stop):
        return {v for v, _, _, _ in modes[mode].disasm_lite(data[pos:stop], pos)}

    def owner(mode, pos):
        seq = ordered[mode]
        n = bisect_right(seq, pos) - 1
        if n < 0 or pos - seq[n] > 4096:
            return None, 'unresolved'
        p = seq[n]
        stop = min(seq[n+1] if n+1 < len(seq) else len(data), p+4100)
        if pos not in boundaries(mode, p, stop):
            return None, 'unresolved'
        return p, entries[mode][p]

    def pair_ok(mode, i, j):
        md = modes[mode]
        if j == i + 4:
            return True
        first = next(md.disasm(data[i:i+4], i, count=1), None)
        if not first or not first.operands:
            return False
        dest = first.operands[0].reg
        cursor = i + 4
        for op in md.disasm(data[cursor:j], cursor):
            if dest in op.regs_access()[1] or op.mnemonic in ('b', 'b.w', 'bx', 'bl', 'blx'):
                return False
            cursor += op.size
        return cursor == j

    xrefs, candidates = [], []
    sources = defaultdict(set)
    owners = defaultdict(set)
    counts = Counter()
    uses = Counter()
    for i, mode, reg, kind, target, extra in sorted(refs):
        if containing(i) is not None or containing(target) is None:
            continue
        if kind == 'movw_movt' and not pair_ok(mode, i, extra):
            continue
        p, evidence = owner(mode, i)
        if not index(target, p is not None or kind != 'adr16'):
            continue
        family, name, source, text = strings[target]
        row = ('candidate', _hex(i), mode, kind, 'r'+str(reg), _hex(extra), _hex(target),
               _hex(p), evidence, family, name, source, text)
        xrefs.append(row)
        counts[mode] += 1
        counts[kind] += 1
        uses[target] += 1
        if p is not None:
            if source:
                sources[mode, p].add(source)
            if name:
                owners[name].add((mode, p))
    for _, site, mode, _, _, _, target, entry, evidence, family, name, _, text in xrefs:
        if not name or not entry:
            continue
        files = sources[mode, int(entry, 16) - BASE]
        # Frequently repeated prefixes are usually subsystem tags. Keep them
        # in the string/xref index, but do not assign them to all callers.
        if family == 'log_prefix' and len(owners[name]) > 5:
            continue
        strength = 'weak' if family in ('call_text', 'log_prefix', 'module_log') or len(owners[name]) > 3 else 'moderate'
        candidates.append(('candidate', entry, mode, name, family, evidence, site, target,
                           strength, len(owners[name]), next(iter(files)) if len(files) == 1 else '', text))
    ptrs = [(_hex(i), _hex(t), 'candidate_data_pointer') for i, t in pointers
            if t in strings and containing(i) is None]
    _write(out / 'names_strings.tsv', 'string_va kind candidate_name source_file text code_xrefs',
           ((_hex(i), *strings[i], uses[i]) for i in sorted(strings)))
    _write(out / 'names_pointers.tsv', 'word_va string_va status', ptrs)
    _write(out / 'names_xrefs.tsv', 'status ref_va isa method register movt_or_literal_va string_va candidate_function_va entry_evidence kind candidate_name source_file text', xrefs)
    _write(out / 'names_candidates.tsv', 'status candidate_function_va isa candidate_name kind entry_evidence ref_va string_va association_strength distinct_entries same_entry_source_hint text', sorted(candidates))
    return {'strings': len(strings), 'referenced_strings': len(uses), 'pointer_candidates': len(ptrs),
            'xrefs': len(xrefs), 'thumb_xrefs': counts['Thumb'], 'arm_xrefs': counts['ARM'],
            'name_candidates': len(candidates), 'candidate_functions': len({r[1:3] for r in candidates}),
            **{k: counts[k] for k in ('movw_movt', 'adr16', 'adr32', 'adr', 'ldr_literal')}}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    print(json.dumps(analyze(args.image.read_bytes(), args.out), indent=2))
