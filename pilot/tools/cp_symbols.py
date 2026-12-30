"""Build a reproducible offline FX30 CP evidence index. No camera access or code execution."""
import argparse
import csv
import json
from pathlib import Path
import re
import sqlite3

from cp_image import BASE, PILOT, SPEC, TARGET, identity, sha
import cp_symbols_calls as calls
import cp_symbols_names as names
import cp_symbols_rtti as rtti
import cp_symbols_tables as tables


def compare(data):
    """Check both declared windows and the complete complement, in memory only."""
    variant = identity(data)['variant']
    header = (PILOT / 'modules/common/cp_uipc.h').read_text(encoding='utf8')
    body = header.split('static const uint8_t fx30_cp_uipc_handler[')[1].split('};')[0]
    handler = bytes(int(v, 16) for v in re.findall(r'0x([a-fA-F0-9]{2})\b', body))
    baseline = bytearray(data)
    diffs = []
    for window in SPEC['patches']:
        off = window['offset']
        stock, upstream = (bytes.fromhex(window[key]) for key in ('before', 'after'))
        actual = data[off:off+len(stock)]
        project = handler if window['id'] == 'uipc-v4-handler' else upstream
        if (len(project) != len(stock) or len(stock) != len(upstream) or
                actual != {'stock': stock, 'upstream': upstream, 'project-uipc': project}[variant]):
            raise ValueError('Inconsistent CP identity: '+window['id'])
        baseline[off:off+len(stock)] = stock
        diffs.append(dict(window=window['id'], offset=hex(off), va=hex(BASE+off), size=len(stock),
                          delta_stock=sum(a != b for a, b in zip(actual, stock)),
                          delta_upstream=sum(a != b for a, b in zip(actual, upstream))))
    if sha(baseline) != TARGET['sha256']:
        raise ValueError('Unexpected CP content outside declared windows')
    for window in SPEC['patches']:
        off, block = window['offset'], bytes.fromhex(window['after'])
        baseline[off:off+len(block)] = block
    if sha(baseline) != TARGET['patched_sha256']:
        raise ValueError('Upstream manifest inconsistent with original')
    return dict(windows=diffs, outside_windows_changed_bytes=0,
                stock_sha256=TARGET['sha256'], upstream_sha256=TARGET['patched_sha256'])


def inventory(data, out):
    signatures = (b'\x7fELF', b'.symtab', b'.dynsym', b'.strtab', b'.dynstr', b'.shstrtab',
                  b'.debug_info', b'.debug_str', b'.gnu_debuglink', b'_ZTV', b'_ZTI', b'_ZN')
    markers = {s.decode('ascii'): data.count(s) for s in signatures}
    markers['ELF'] = markers.pop('\x7fELF')
    counts = {}
    with (out/'literals.tsv').open('w', encoding='utf8', newline='') as file:
        writer = csv.writer(file, delimiter='\t', lineterminator='\n')
        writer.writerow(('string_va', 'file_offset', 'encoding', 'text'))
        for codec, pattern in [('ascii', rb'([\t\n\r -~]{4,})\0'),
                               ('utf-16-le', rb'((?:[\t\n\r -~]\0){4,})\0\0')]:
            count = 0
            for m in re.finditer(pattern, data):
                value = m[1].decode(codec).replace('\t',r'\t').replace('\r',r'\r').replace('\n',r'\n')
                writer.writerow((f'0x{BASE+m.start():08x}', hex(m.start()), codec, value))
                count += 1
            counts[codec] = count
    return dict(markers=markers, printable_runs=counts)


def import_tsv(db, path):
    # names_* escapes control characters but uses literal quotes. Other TSVs use csv quoting.
    with path.open(encoding='utf8', newline='') as file:
        reader = csv.reader(file, delimiter='\t', quoting=csv.QUOTE_NONE if path.stem.startswith('names_') else csv.QUOTE_MINIMAL)
        fields = next(reader)
        if not all(re.fullmatch('[a-z0-9_]+', x) for x in [path.stem, *fields]):
            raise ValueError('Unexpected table or field name')
        cols = ','.join(f'"{key}" TEXT' for key in fields)
        db.execute(f'CREATE TABLE "{path.stem}" ({cols})')
        vas = [i for i, name in enumerate(fields) if name.endswith('_va')]
        def rows():
            for row in reader:
                for i in vas:
                    if row[i]:
                        row[i] = f'0x{int(row[i], 16):08x}'
                yield row
        db.executemany(f'INSERT INTO "{path.stem}" VALUES ({",".join("?" for _ in fields)})', rows())
        return db.execute(f'SELECT count(*) FROM "{path.stem}"').fetchone()[0]


# Each row is evidence at that exact address. Do not propagate names across
# unwind ranges or pick one class name for a shared virtual implementation.
INDEX = '''
CREATE INDEX targets ON calls_xrefs(target_va);
CREATE INDEX callers ON calls_xrefs(flow_root_va);
CREATE INDEX names_by_entry ON names_candidates(candidate_function_va);
CREATE INDEX names_by_string ON names_xrefs(string_va);
CREATE INDEX slots_by_target ON rtti_slots(function_va);
CREATE INDEX type_names ON rtti_types(name);
CREATE INDEX regions ON tables_exidx(region_va);
CREATE TABLE function_index AS
WITH facts(va,isa,source,detail) AS (
 SELECT candidate_function_va,isa,'flow',evidence FROM calls_functions
 UNION ALL SELECT candidate_function_va,isa,'name',candidate_name FROM names_candidates
 UNION ALL SELECT target_va,isa,'token',token FROM tables_named WHERE target_va<>''
 UNION ALL SELECT target_va,isa,kind,table_va FROM tables_functions
 UNION ALL SELECT function_va,isa,'virtual',name FROM rtti_slots WHERE function_va<>''
), summary AS (
 SELECT va,isa,group_concat(DISTINCT source) AS sources,
 max(CASE WHEN source='flow' THEN detail END) AS flow_evidence,
 group_concat(DISTINCT CASE WHEN source='name' THEN detail END) AS candidate_names,
 group_concat(DISTINCT CASE WHEN source='token' THEN detail END) AS dispatch_tokens,
 group_concat(DISTINCT CASE WHEN source='virtual' THEN detail END) AS virtual_classes
 FROM facts GROUP BY va,isa
)
SELECT s.*,e.kind AS exact_exidx_start FROM summary s
LEFT JOIN tables_exidx e ON s.va=e.region_va;
CREATE UNIQUE INDEX function_by_va_isa ON function_index(va,isa);
'''


def catalog(out):
    db = sqlite3.connect(out/'symbols.sqlite3')
    try:
        rows = {p.stem: import_tsv(db, p) for p in sorted(out.glob('*.tsv'))}
        db.executescript(INDEX)
        with (out/'function_index.tsv').open('w', encoding='utf8', newline='') as f:
            writer = csv.writer(f, delimiter='\t', lineterminator='\n')
            cur = db.execute('SELECT * FROM function_index ORDER BY va,isa')
            writer.writerow([c[0] for c in cur.description])
            writer.writerows(cur)
        rows['function_index'] = db.execute('SELECT count(*) FROM function_index').fetchone()[0]
        if db.execute('PRAGMA integrity_check').fetchall() != [('ok',)]:
            raise ValueError('Failed SQLite integrity check')
        return rows
    finally:
        db.close()


def tagged_targets(data, out):
    # Handlers and virtual slots carry the ISA bit. Do not promote mere
    # monotone runs, string guesses or an untagged unwind range to this tier.
    for file, label in [('tables_functions', 'bounded_blx'), ('tables_named', 'handler'), ('rtti_slots', 'vslot')]:
        with (out/(file+'.tsv')).open(encoding='utf8', newline='') as f:
            for row in csv.DictReader(f, delimiter='\t'):
                if row.get('kind') == 'sorted_candidate':
                    continue
                pos, ptr = int(row['slot_va'], 16)-BASE, int(row['raw_ptr'], 16)
                if data[pos:pos+4] != ptr.to_bytes(4, 'little'):
                    raise ValueError('Pointer readback failed: '+row['slot_va'])
                if ptr:
                    yield ptr, label


def analyze(image, out):
    data = image.read_bytes()
    report = dict(image=identity(data), base=hex(BASE), comparison=compare(data))
    out.mkdir(parents=True, exist_ok=False)
    for stage, scan in [('inventory', inventory), ('tables', tables.analyze), ('rtti', rtti.analyze),
                        ('names', names.analyze)]:
        report[stage] = scan(data, out)
        print(stage, report[stage], flush=True)
    report['calls'] = calls.analyze(data, out, tagged=tagged_targets(data, out))
    print('calls', report['calls'], flush=True)
    report['rows'] = catalog(out)
    report['sha256'] = {p.name: sha(p.read_bytes()) for p in sorted(out.iterdir()) if p.is_file()}
    (out/'manifest.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf8')
    print(report['rows'])


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('image', type=Path)
    cli.add_argument('out', type=Path, help='New directory for private analysis artifacts')
    args = cli.parse_args()
    analyze(args.image, args.out)
