"""Recover FX30 6.01 CP ARM32 class RTTI and RTTI-backed vtable address points.

Input is the flat cpapp-b image, not an ELF or an update container. Addresses
are CP VAs. A type's identity is its descriptor VA, not its (possibly local)
name. A header begins at offset-to-top, NOT necessarily at the start of _ZTV.
Slot extents and code targets are inferences, not linker symbols or proof of
execution. Tables without RTTI and non-class type_info kinds are out of scope.
"""
import argparse
import csv
import json
import re
import shutil
import struct
import subprocess
import sys
from array import array
from collections import Counter
from pathlib import Path

BASE = 0x108000
# End of ordinary code in this build (start of the interworking veneer pool).
# Do not classify pointers into strings, RTTI, or other mapped data as code.
CODE_END = 0xb79570
KINDS = {'class': '__class_type_info', 'si': '__si_class_type_info',
         'vmi': '__vmi_class_type_info'}


def _signed(x):
    return x if x < 0x80000000 else x - 0x100000000


def _matches(data, key):
    pos = data.find(key)
    while pos >= 0:
        yield pos
        pos = data.find(key, pos + 1)


def _roots(data, words):
    """Resolve ABI vptrs via name -> descriptor -> primary address point."""
    roots = {}
    for kind, name in KINDS.items():
        key = f'N10__cxxabiv1{len(name)}{name}E\0'.encode('ascii')
        pairs = set()
        for pos in _matches(data, key):
            for ref in _matches(data, struct.pack('<I', BASE + pos)):
                if ref % 4 or ref < 4 or ref + 8 > len(data):
                    continue
                desc = BASE + ref - 4
                for hdr in _matches(data, struct.pack('<II', 0, desc)):
                    if not hdr % 4 and hdr + 12 <= len(data):
                        pairs.add((desc, BASE + hdr + 8))
        if len(pairs) != 1:
            raise ValueError(f'Expected one {name} root, found {len(pairs)}; check flat CP image/base')
        roots[kind] = pairs.pop()
    for kind, (desc, _) in roots.items():
        i = (desc - BASE) // 4
        if words[i] != roots['si'][1] or (kind != 'class' and words[i+2] != roots['class'][0]):
            raise ValueError('Inconsistent CP ABI type_info hierarchy')
    return {ap: kind for kind, (_, ap) in roots.items()}


def _names(raw):
    """Optional batch demangling. No dependency on a particular host toolchain."""
    names = sorted({s.removeprefix('*') for s in raw})
    result = {}
    tool = shutil.which('c++filt')
    if tool:
        try:
            proc = subprocess.run([tool, '-n', '-t'], timeout=30, check=True,
                                  input=('\n'.join(names)+'\n').encode('ascii'), capture_output=True)
            lines = proc.stdout.decode('utf-8', 'replace').splitlines()
            if len(lines) == len(names):
                result = {s: d for s, d in zip(names, lines) if d and d != s}
        except (OSError, subprocess.SubprocessError):
            pass
    return result


def _descriptors(data, w, roots):
    types = {}
    hits = 0
    for i, ptr in enumerate(w):
        if ptr not in roots:
            continue
        hits += 1
        if i+1 >= len(w) or not BASE <= w[i+1] < BASE + len(data):
            continue
        p = w[i+1] - BASE  # names need not be word-aligned
        end = data.find(b'\0', p, p+4096)
        if end < 0 or not re.fullmatch(rb'\*?[A-Za-z0-9_$.]+', data[p:end]):
            continue
        kind = roots[ptr]
        bases, flags, size = [], None, 2
        if kind == 'si':
            if i+3 > len(w):
                continue
            bases, size = [(w[i+2], None)], 3
        elif kind == 'vmi':
            if i+4 > len(w):
                continue
            flags, count = w[i+2], w[i+3]
            size = 4 + 2*count
            if not count or i+size > len(w):
                continue
            bases = [(w[j], w[j+1]) for j in range(i+4, i+size, 2)]
        types[BASE+4*i] = (kind, data[p:end].decode('ascii'), flags, size, bases)
    # Don't accept a name-like string and a dangling pointer as inheritance.
    while True:
        invalid = [t for t, (_, _, _, _, edges) in types.items()
                   if any(b not in types or b == t for b, _ in edges)]
        if not invalid:
            break
        for t in invalid:
            del types[t]
    if not set(roots) <= {w[(t-BASE)//4] for t in types}:
        raise ValueError('Incomplete CP RTTI roots')
    return types, hits - len(types)


def _isa(w, ptr):
    if not BASE <= ptr < CODE_END:
        return None
    if ptr & 1:
        return 'Thumb'
    if ptr % 4:
        return None
    # Avoid even scalars in trailing record arrays. Conservative ARM starts:
    # STMDB sp!, BX lr, B (e.g. a forwarding thunk).
    ins = w[(ptr-BASE)//4]
    if ins >> 16 == 0xe92d or ins == 0xe12fff1e or ins >> 24 == 0xea:
        return 'ARM'
    return None


def _secondary_matches(w, types, primary, t, displacement):
    """Find base paths with this subobject offset, not proof of slot ownership.

    Follow offset-zero chains (e.g. SI inheriting a VMI layout). Only read a
    virtual-base displacement through a shared primary address point. Stop at
    the first matching subobject on each path, not its own primary bases.
    """
    pending = [((t,), 0)]
    while pending:
        path, offset = pending.pop()
        for base, flags in types[path[-1]][4]:
            if base in path:
                continue
            delta = _signed(flags or 0) >> 8
            entry = None
            if (flags or 0) & 1:
                if offset or delta > -12 or delta % 4 or primary + delta < BASE:
                    continue
                entry = primary + delta
                delta = _signed(w[(entry-BASE)//4])
            total = offset + delta
            if total == displacement:
                yield base, path + (base,), entry
            elif entry is None and 0 <= total < displacement:
                pending.append((path + (base,), total))


def _write(out, name, fields, rows):
    with (out / ('rtti_' + name + '.tsv')).open('w', encoding='utf-8', newline='') as f:
        writer = csv.writer(f, delimiter='\t', lineterminator='\n')
        writer.writerow(fields.split())
        writer.writerows(rows)


def analyze(data: bytes, out: Path) -> dict:
    """Write UTF-8 TSVs; counts include explicitly tagged candidates unless split."""
    if len(data) < CODE_END - BASE:
        raise ValueError('Image shorter than expected FX30 6.01 code region')
    w = memoryview(data)[:len(data)//4*4].cast('I')
    if sys.byteorder != 'little':
        w = array('I', w)
        w.byteswap()
    roots = _roots(data, w)
    types, rejected = _descriptors(data, w, roots)
    decoded = _names(row[1] for row in types.values())
    names = {t: decoded.get(row[1].removeprefix('*'), row[1]) for t, row in types.items()}
    occupied = set()
    virtual = set()
    edges = []
    for t, (kind, raw, flags, size, bases) in types.items():
        i = (t-BASE)//4
        occupied.update(range(i, i+size))
        for n, (b, of) in enumerate(bases):
            # SI implies one public, non-virtual base at zero; no flags word.
            bits = 2 if of is None else of
            virt = bits & 1
            if virt:
                virtual.add(t)
            edges.append((hex(t), names[t], n, hex(t+(8 if of is None else 16+8*n)),
                          hex(b), names[b], '' if of is None else hex(of), (bits>>1)&1, virt,
                          'vbase_entry_from_address_point' if virt else 'base_from_object', _signed(bits)>>8))

    # Collect all non-descriptor references first so scanning can't eat the
    # next header. Positive construction offsets are not assumed to be tables.
    headers = {}
    other = []
    for i, t in enumerate(w):
        if t not in types or i in occupied or not i or i+1 >= len(w):
            continue
        top = _signed(w[i-1])
        if -0x100000 <= top <= 0 and top % 4 == 0 and i-1 not in occupied:
            headers[i-1] = t
        else:
            other.append((hex(BASE+4*i), hex(t), names[t], top, hex(w[i+1]), 'nonstandard_offset'))

    tables, slots = [], []
    per_type, modes, positions = Counter(), Counter(), Counter()
    targets = set()
    null_candidates = 0
    primaries, matches = {}, []
    # The Thumb stub loads the diagnostic string at 0xdce55c. Only annotate
    # when both original bytes and message agree; do not invent method names.
    pure_stub = (data.startswith(bytes.fromhex('08b54ef25c511b22c0f2dc01'), 0x5558d4-BASE)
                 and data.startswith(b'pure virtual method called', 0xdce55c-BASE))
    for h, t in headers.items():
        j = start = h+2
        ap = BASE+4*start
        top = _signed(w[h])
        role = 'primary' if not top else 'secondary'
        # Abstract classes can have a pair of null destructor slots. Do not
        # bridge nulls after code; adjacent member-pointer arrays mimic slots.
        if (j+2 <= len(w) and not w[j] and not w[j+1]
                and j not in headers and j+1 not in headers):
            j += 2
        code_start = j
        while j < len(w) and j not in headers and j not in occupied and _isa(w, w[j]):
            j += 1
        status, refs = 'structural', []
        if j == code_start:
            if j == start+2 and t in virtual:
                refs = [hex(BASE+p) for p in _matches(data, struct.pack('<I', ap)) if p%4 == 0]
            if not refs:
                other.append((hex(ap-4), hex(t), names[t], top, hex(w[start]), 'no_code_or_vtt_evidence'))
                continue
            status = 'candidate_construction_null'
            null_candidates += 1
        stop = ('image_end' if j == len(w) else 'next_header' if j in headers else
                'typeinfo' if j in occupied else 'null' if not w[j] else 'non_code')
        if top == 0:
            primaries[t] = ap
        elif t in primaries:
            primary = primaries[t]
            for base, path, entry in _secondary_matches(w, types, primary, t, -top):
                matches.append((hex(ap), hex(primary), hex(t), hex(base), names[base], -top,
                                '>'.join(map(hex, path)), hex(entry) if entry else '', 'candidate'))
        per_type[t] += 1
        positions[role] += 1
        tables.append((hex(ap-8), hex(ap), hex(t), names[t], role, top, status, j-start,
                       j-code_start, hex(BASE+4*j), stop, ','.join(refs)))
        for k in range(start, j):
            ptr = w[k]
            isa = _isa(w, ptr) if ptr else 'null'
            modes[isa] += 1
            if ptr:
                targets.add((ptr & ~1, isa))
            slots.append((hex(ap), hex(t), names[t], status, k-start, hex(BASE+4*k), hex(ptr),
                          hex(ptr & ~1) if ptr else '', isa, 'candidate_target' if ptr else 'null',
                          'pure_virtual_stub' if pure_stub and ptr == 0x5558d5 else ''))

    rows = []
    for t, (kind, raw, flags, size, bases) in types.items():
        i = (t-BASE)//4
        rows.append((hex(t), kind, hex(w[i]), hex(w[i+1]), raw, names[t],
                     'demangled' if raw.removeprefix('*') in decoded else 'raw', int(raw.startswith('*')),
                     size*4, '' if flags is None else hex(flags), len(bases), per_type[t]))
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    _write(out, 'types', 'typeinfo_va kind meta_vptr_va name_va raw_name name name_status non_unique '
           'descriptor_bytes vmi_flags base_count address_point_count', rows)
    _write(out, 'bases', 'derived_va derived_name base_index base_ref_va base_va base_name offset_flags '
           'is_public is_virtual offset_kind offset_bytes', edges)
    _write(out, 'vtables', 'header_va address_point_va typeinfo_va name role offset_to_top_bytes status '
           'slot_count code_slots inferred_end_va stop_reason null_table_ref_vas', tables)
    _write(out, 'slots', 'address_point_va typeinfo_va name table_status slot_index slot_va raw_ptr '
           'function_va isa status target_hint', slots)
    _write(out, 'secondary_bases', 'address_point_va primary_address_point_va typeinfo_va base_va '
           'base_name subobject_offset_bytes path_vas vbase_entry_va status', matches)
    _write(out, 'other_refs', 'ref_va typeinfo_va name preceding_i32 following_word reason', sorted(other, key=lambda r: int(r[0], 16)))
    kinds = Counter(row[0] for row in types.values())
    return {'types': len(rows), 'unique_raw_names': len({r[1] for r in types.values()}),
            'demangled_types': sum(r[6] == 'demangled' for r in rows),
            **{k+'_types': kinds[k] for k in KINDS}, 'rejected_meta_refs': rejected,
            'bases': len(edges), 'virtual_bases': sum(e[8] for e in edges),
            'types_with_vtables': len(per_type), 'vtables': len(tables),
            'primary': positions['primary'], 'secondary': positions['secondary'],
            'structural_vtables': len(tables)-null_candidates, 'candidate_null_vtables': null_candidates,
            'secondary_with_candidate_base': len({r[0] for r in matches}),
            'pure_virtual_slots': sum(bool(r[-1]) for r in slots),
            'slots': len(slots), 'thumb_slots': modes['Thumb'], 'arm_slots': modes['ARM'],
            'null_slots': modes['null'], 'distinct_code_targets': len(targets), 'other_refs': len(other)}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    print(json.dumps(analyze(args.image.read_bytes(), args.out), indent=2))
