"""Offline CP table inventory for FX30 cpapp-b (flat little-endian ARM image).

No firmware execution, cached analysis, or device I/O. All VAs are image VAs.
EHABI describes *regions*, not necessarily individual functions. Native command
labels describe handlers, not linker symbols. Sorted runs without a witnessed
indirect call are deliberately reported as candidates, never as symbols.
"""
import argparse
import csv
import json
import re
import struct
from collections import Counter
from pathlib import Path

BASE = 0x108000
U32 = struct.Struct('<I')
U16 = struct.Struct('<H')


def _hex(n):
    return '' if n is None else f'0x{n:08x}'


def _write(path, header, rows):
    with path.open('w', encoding='utf-8', newline='') as f:
        writer = csv.writer(f, delimiter='\t', lineterminator='\n')
        writer.writerow(header.split())
        writer.writerows(rows)


def _prel(place, word):
    # Offset is relative to THIS word, not the start of the pair.
    return place + ((word ^ 0x40000000) - 0x40000000)


def _imm(data, off, op, reg):
    """Thumb MOVW / MOVT imm16, rejecting wrong opcode or register."""
    a, b = struct.unpack_from('<HH', data, off)
    if a & 0xfbf0 != op or b & 0x8f00 != reg << 8:
        return None
    return ((a & 15) << 12) | ((a & 1024) << 1) | ((b >> 4) & 0x700) | (b & 255)


def _bounds(data):
    # CP unwinder: movw r1,end; movw r0,start; movt r1; movt r0;
    # subs r1,r1,r0; asrs r1,r1,#3; str r1,[sp,#4]. Do not infer a
    # table from these constants alone: independently check every record.
    for m in re.finditer(rb'\x09\x1a\xc9\x10\x01\x91', data):
        p = m.start() - 16
        if p < 0 or p & 1:
            continue
        v = [_imm(data, p + 4*i, 0xf240 if i < 2 else 0xf2c0, 1-i%2)
             for i in range(4)]
        if None in v:
            continue
        start, end = v[1] | v[3] << 16, v[0] | v[2] << 16
        if BASE <= start < end <= BASE + len(data) and not (start & 3 or (end-start) % 8):
            yield (start, end), BASE+p


def _entry(data, pos, first):
    """Strict 32-bit EHABI subset seen in this CP; reject invalid extab pointers."""
    site = BASE + pos
    fn = _prel(site, first)
    if not BASE <= fn < BASE+len(data) or fn & 1 or first >= 0x80000000 or not first:
        return None
    word = U32.unpack_from(data, pos+4)[0]
    ext = head = personality = None
    if word == 1:
        kind = 'cantunwind'
    elif word >> 24 == 0x80:
        kind = 'inline'
    elif 1 < word < 0x80000000:
        ext = _prel(site+4, word)
        if ext & 3 or not BASE <= ext <= BASE+len(data)-4:
            return None
        head = U32.unpack_from(data, ext-BASE)[0]
        if head >> 24 in (0x80, 0x81, 0x82):
            kind = 'compact'
            size = 4 if head >> 24 == 0x80 else 4 + 4*((head >> 16) & 255)
        elif 0 < head < 0x80000000:
            kind = 'generic'
            personality = _prel(ext, head)
            if not BASE <= personality < BASE+len(data) or (personality & 3) == 2:
                return None
            size = 8
        else:
            return None
        if ext + size > BASE + len(data):
            return None
    else:
        return None
    return site, fn, first, word, kind, ext, head, personality


def _arm_payload(data, run):
    """Separate A32 vector block. Report image coordinates, not its runtime base."""
    start = (run[0][1] & ~0xfff) - BASE
    end = run[-1][0]+8-BASE
    if start < 0 or start+0x20c > len(data):
        return False
    # Seven PC-relative loads select the seven vector offsets; the startup
    # literal at +208 also equals the end of this index relative to the block.
    return (struct.unpack_from('<8I', data, start) == (0xea000022,) + (0xe59ff068,)*7
            and struct.unpack_from('<7I', data, start+0x74) == (32, 36, 40, 44, 48, 52, 112)
            and U32.unpack_from(data, start+0x208)[0] == end-start
            and all(r[1] % 4 == 0 for r in run))


def _exidx(data):
    """Scan both word phases, even across large gaps between code regions."""
    bounds = dict(_bounds(data))
    # The flat CP's text and extab precede exidx. For unreferenced runs,
    # insist on mixed encodings, extab locality and a final CANTUNWIND.
    def accept(run):
        if not run:
            return
        lo, hi = run[0][0], run[-1][0]+8
        ref = bounds.get((lo, hi))
        if len(run) < (8 if ref else 64) or run[-1][1] >= lo:
            return
        if any(lo < b and a < hi and (a,b) != (lo,hi) for a,b in bounds):
            return  # damaged referenced table: never report its fragments
        ext = [r[5] for r in run if r[5] is not None]
        if ext and not (run[-1][1] < min(ext) <= max(ext) < lo):
            return
        if not ref and (run[-1][4] != 'cantunwind' or len(set(ext)) < (7 if _arm_payload(data, run) else 8) or
                        sum(r[4] == 'inline' for r in run) < 4):
            return
        yield ref, run

    for phase in (0, 4):
        run = []
        for pos in range(phase, len(data)-7, 8):
            first = U32.unpack_from(data, pos)[0]
            # Negative PREL31 pointing into the image. Cheap filter also
            # excludes fill, positive integers, literal addresses and strings.
            item = None
            if 0x80000000-pos <= first < 0x80000000 and not first & 1:
                item = _entry(data, pos, first)
            if run and (item is None or item[1] <= run[-1][1]):
                yield from accept(run)
                run = []
            if item:
                run.append(item)
        yield from accept(run)


def _dispatch(data):
    """Recover bounded pointer arrays, not just stretches of increasing words.

    CMP r0,#max; BHI reject; MOVW/MOVT r1,table; B common (or fallthrough).
    Common: LDR.W r1,[r1,r0,LSL #2]; MOV r0,sp; BLX r1. Require shared reject.
    """
    for m in re.finditer(bytes.fromhex('51f8201068468847'), data):
        end = m.start()
        if end & 1:
            continue
        for p in range(max(6, end-2054), end-7, 2):
            lo = _imm(data, p, 0xf240, 1)
            if lo is None:
                continue
            hi = _imm(data, p+4, 0xf2c0, 1)
            if hi is None:
                continue
            if p+8 != end:
                branch = U16.unpack_from(data, p+8)[0]
                if branch & 0xfc00 != 0xe000 or p+12+2*(branch & 1023) != end:
                    continue
            a, b, c = struct.unpack_from('<HHH', data, p-6)
            if b >> 8 == 0x28 and c >> 8 == 0xd8:
                count = (b & 255)+1
                reject = p+2+2*((c & 255)-256)
                if not c & 128:
                    continue
            elif a >> 8 == 0x28 and b == 0xf63f and c & 0xf800 == 0xa800:
                count = (a & 255)+1
                reject = p+2+2*((c & 2047)-2048)
            else:
                continue
            table = lo | hi << 16
            if table & 3 or not BASE <= table <= BASE+len(data)-4*count or reject < 0:
                continue
            ptrs = struct.unpack_from(f'<{count}I', data, table-BASE)
            if all(x & 1 and BASE < x < BASE+len(data) for x in ptrs):
                yield table, ptrs, BASE+p, BASE+end+6, BASE+reject


def _code_hint(data, ptr, starts):
    addr = ptr & ~1
    if addr in starts:
        return 'exidx'
    off = addr-BASE
    if not 0 <= off <= len(data)-4:
        return ''
    w = U32.unpack_from(data, off)[0]
    if ptr & 1:
        if w & 0xff00 == 0xb500 or w & 0xffff == 0xe92d:
            return 'thumb_push'
        if w & 0xfbf0 == 0xf240:
            return 'thumb_movw'
        if off >= 2 and U16.unpack_from(data, off-2)[0] in (0x4770, 0x4778):
            return 'after_bx'
    elif w >> 16 == 0xe92d:
        return 'arm_push'
    return ''


def _sorted_runs(data, starts, excluded):
    """Contiguous monotone absolute pointers; reject numeric ramps and strings."""
    run = []
    n = len(data) // 4
    for i in range(n+1):
        ptr = U32.unpack_from(data, i*4)[0] if i < n else 0
        site = BASE+4*i
        valid = BASE <= ptr < BASE+len(data) and ptr % 4 != 2 and site not in excluded
        if run and (not valid or (ptr ^ run[-1]) & 1 or not 0 < ptr-run[-1] <= 0x10000):
            if len(run) >= 8:
                hints = [_code_hint(data, x, starts) for x in run]
                if sum(bool(v) for v in hints)*2 >= len(run):
                    yield site-len(run)*4, run
            run = []
        if valid:
            run.append(ptr)


_KEY = re.compile(rb'[A-Za-z0-9_.?+-]{1,64}\x00')
_HELP = re.compile(rb'[\x09\x0a\x0d\x20-\x7e\x80-\xff]{0,1024}\x00')


def _text(data, addr, pattern):
    if BASE <= addr < BASE+len(data):
        match = pattern.match(data, addr-BASE)
        if match:
            try:
                text = match[0][:-1].decode('utf-8')
            except UnicodeDecodeError:
                return None
            return text.replace('\t', '\\t').replace('\r', '\\r').replace('\n', '\\n')
    return None


def _named(data, starts):
    # Two CP layouts: {token,help,handler} and {token,handler,help}.
    # Never assign the previous/next record's text merely by adjacency.
    # Require coherent records and a terminating null triple. A null callback
    # inside a table is a reserved slot, not a function at address zero.
    for m in re.finditer(rb'(?<!\x00)\x00{12,}', data):
        # A pointer can end with one or more zero bytes; try the first aligned
        # boundary after the last nonzero byte, also account for null callback.
        end = (m.start()+3) & ~3
        for stop in (end, end+4):
            if stop+12 > m.end():
                continue
            for slot in (1,2):
                rows = []
                for pos in range(stop-12, -1, -12):
                    rec = struct.unpack_from('<III', data, pos)
                    ptr = rec[slot]
                    # This family stores labels in the data region above code.
                    # In particular do not absorb the preceding string-only
                    # array as a spurious Thumb pointer (odd string address).
                    if ptr and not (BASE < ptr < min(rec[0], rec[3-slot]) and ptr & 1):
                        break
                    key = _text(data, rec[0], _KEY)
                    label = _text(data, rec[3-slot], _HELP)
                    if not ptr and key is None and _text(data, rec[0], _HELP) == '':
                        key = ''  # continuation line of the preceding help text
                    if not ptr and key == '' and not rec[3-slot]:
                        label = ''  # spacer (token still points to the empty string)
                    if key is None or label is None or (ptr and not key):
                        break
                    rows.append((BASE+pos, rec[0], key, rec[3-slot], label, ptr))
                if len(rows) < 3 or len({r[2] for r in rows}) < 3:
                    continue
                active = [r[-1] for r in rows if r[-1]]
                if len(active) < 3 or sum(bool(_code_hint(data, x, starts)) for x in active)*2 < len(active):
                    continue
                yield slot, rows[::-1]


def _references(data, wanted):
    """Independent MOVW/MOVT materializations of recovered table bases.

    Report both instructions for review. A same-register pair alone does not
    prove reachability, absence of a clobber or use of a particular slot.
    """
    lows = {addr & 0xffff for addr in wanted}
    for m in re.finditer(rb'[\x40-\x4f][\xf2\xf6].[\x00-\x7f]', data, re.S):
        p = m.start()
        if p & 1:
            continue
        reg = data[p+3] & 15
        lo = _imm(data, p, 0xf240, reg)
        if lo not in lows:
            continue
        for q in range(p+4, min(p+26, len(data)-3), 2):
            if _imm(data, q, 0xf240, reg) is not None:
                break
            hi = _imm(data, q, 0xf2c0, reg)
            if hi is not None:
                target = lo | (hi << 16)
                if target in wanted:
                    yield target, wanted[target], BASE+p, BASE+q, reg
                break


def analyze(data: bytes, out: Path) -> dict:
    """Write UTF-8 tables*.tsv in out; return JSON-compatible counts."""
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    tables = sorted(_exidx(data), key=lambda t: t[1][0][0])
    starts = {r[1] for _,run in tables for r in run}
    kinds = Counter(r[4] for _,run in tables for r in run)
    def regions():
        for _, run in tables:
            for i, (site,fn,w1,w2,kind,ext,head,personality) in enumerate(run):
                nxt = run[i+1][1] if i+1 < len(run) else None
                yield (_hex(run[0][0]), _hex(site), _hex(site-BASE), _hex(fn), _hex(fn-BASE),
                       _hex(nxt), _hex(w1), _hex(w2), kind, _hex(ext), _hex(head),
                       _hex(personality), _hex(personality & ~1 if personality else None))
    _write(out/'tables_exidx.tsv', 'table_va entry_va entry_offset region_va region_offset next_region_va prel31_word unwind_word kind extab_va extab_word personality_ptr personality_va', regions())
    _write(out/'tables_exidx_ranges.tsv', 'table_va end_exclusive_va bounds_code_va entries first_region_va last_region_va evidence',
           ((_hex(run[0][0]), _hex(run[-1][0]+8), _hex(ref), len(run), _hex(run[0][1]), _hex(run[-1][1]),
             'unwinder_bounds' if ref else 'arm_vector_block' if _arm_payload(data, run) else 'structural')
            for ref,run in tables))

    dispatch = list(_dispatch(data))
    rejects = Counter((call,reject) for _,_,_,call,reject in dispatch)
    arrays = []
    entries = []
    excluded = set()
    for table,ptrs,load,call,reject in sorted(dispatch):
        if rejects[call,reject] < 2:
            continue
        arrays.append(('bounded_blx', table, ptrs, load, call, reject))
        excluded.update(range(table,table+4*len(ptrs),4))
    bounded = len(arrays)
    for table,ptrs in _sorted_runs(data, starts, excluded):
        arrays.append(('sorted_candidate', table, ptrs, None, None, None))
    overview = []
    for kind,table,ptrs,load,call,reject in sorted(arrays, key=lambda t:t[1]):
        ordered = all(a < b for a,b in zip(ptrs,ptrs[1:]))
        overview.append((kind, _hex(table), _hex(table+len(ptrs)*4), len(ptrs), int(ordered),
                         _hex(load), _hex(call), _hex(reject)))
        for i,x in enumerate(ptrs):
            entries.append((kind, _hex(table), i, _hex(table+4*i), _hex(x), _hex(x & ~1),
                            _hex((x & ~1)-BASE), 'Thumb' if x & 1 else 'ARM', _code_hint(data,x,starts)))
    _write(out/'tables_arrays.tsv', 'kind table_va end_exclusive_va entries strictly_sorted load_va blx_va reject_va', overview)
    _write(out/'tables_functions.tsv', 'kind table_va index slot_va raw_ptr target_va target_offset isa evidence', entries)

    named = sorted(_named(data, starts), key=lambda t:t[1][0][0])
    handlers = []
    for slot,rows in named:
        for pos,key_va,key,desc_va,desc,ptr in rows:
            handlers.append((_hex(rows[0][0]), _hex(pos), _hex(key_va), key, _hex(desc_va), desc,
                             _hex(pos+4*slot), _hex(ptr), _hex(ptr & ~1 if ptr else None),
                             _hex((ptr & ~1)-BASE if ptr else None), 'Thumb' if ptr else 'no_callback',
                             _code_hint(data,ptr,starts) if ptr else ''))
    _write(out/'tables_named.tsv', 'table_va record_va token_va token label_va label slot_va raw_ptr target_va target_offset isa evidence', handlers)
    bases = {table:kind for kind,table,*_ in arrays}
    bases.update({rows[0][0]:'named' for _,rows in named})
    bases.update({run[0][0]:'exidx' for _,run in tables})
    refs = sorted(_references(data, bases))
    _write(out/'tables_refs.tsv', 'table_va kind movw_va movt_va register',
           ((_hex(t), k, _hex(p), _hex(q), f'r{r}') for t,k,p,q,r in refs))
    return dict(exidx_tables=len(tables), exidx_entries=sum(kinds.values()),
                exidx_bounds_refs=sum(bool(ref) for ref,_ in tables),
                cantunwind=kinds['cantunwind'], inline=kinds['inline'],
                extab_compact=kinds['compact'], extab_generic=kinds['generic'],
                bounded_tables=bounded, bounded_slots=sum(len(a[2]) for a in arrays[:bounded]),
                table_base_pairs=len(refs), named_bases_referenced=len({t for t,k,*_ in refs if k=='named'}),
                sorted_candidates=len(arrays)-bounded, sorted_candidate_slots=sum(len(a[2]) for a in arrays[bounded:]),
                named_tables=len(named), named_records=len(handlers),
                named_handlers=sum(bool(r[8]) for r in handlers),
                unique_named_targets=len({r[8] for r in handlers if r[8]}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    print(json.dumps(analyze(args.image.read_bytes(), args.out), indent=2))
