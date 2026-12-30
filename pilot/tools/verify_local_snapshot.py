"""Check the private FX30 6.01 capture and symbol exports offline; never extract or write.

These checks establish consistency with local manifests, not firmware authenticity
or suitability for recovery. Run separately from the public, fixture-only suite.
"""
import csv
import hashlib
import json
import ntpath
import sqlite3
import stat
import sys
import zipfile
from contextlib import closing
from pathlib import PureWindowsPath

if __package__:
    from . import local_paths as paths
else:
    import local_paths as paths


def require(ok, message):
    if not ok:
        raise ValueError(message)


def reserved(part):
    if hasattr(ntpath, 'isreserved'):
        return ntpath.isreserved(part)
    return PureWindowsPath(part).is_reserved()


def checked_path(base, name):
    """Only ordinary relative components, including on case-sensitive WSL."""
    path = base
    for part in name.split('/'):
        require(part not in ('', '.', '..') and not part.endswith((' ', '.')) and
                not any(c in part for c in ':\\\0') and not reserved(part),
                f'unsafe manifest path: {name!r}')
        path = path / part
        info = path.lstat()
        require(not stat.S_ISLNK(info.st_mode) and not (
            getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT),
            f'unexpected link: {path}')
    require(stat.S_ISREG(info.st_mode) or stat.S_ISDIR(info.st_mode), f'not an ordinary path: {path}')
    return path


def digest(fp):
    h = hashlib.sha256()
    for block in iter(lambda: fp.read(1024 * 1024), b''):
        h.update(block)
    return h.hexdigest()


def check_file(base, name, expected, size=None):
    path = checked_path(base, name)
    with path.open('rb') as fp:
        require(size is None or path.stat().st_size == size, f'size mismatch: {path}')
        require(digest(fp) == expected, f'SHA-256 mismatch: {path}')


def table(base, name):
    with checked_path(base, name).open(encoding='utf-8-sig', newline='') as fp:
        return list(csv.DictReader(fp, delimiter='\t'))


def manifest(base, field, required):
    doc = json.loads(checked_path(base, 'manifest.json').read_text(encoding='utf-8'))
    hashes = doc[field]
    require(required <= hashes.keys(), f'incomplete manifest: {base}')
    for name, expected in hashes.items():
        check_file(base, name, expected)
    return doc


def symbols(base):
    doc = manifest(base, 'sha256', {'symbols.sqlite3'})
    path = checked_path(base, 'symbols.sqlite3')
    for suffix in ('-journal', '-wal', '-shm'):
        sidecar = path.with_name(path.name + suffix)
        require(not sidecar.exists() and not sidecar.is_symlink(), f'active or unclean DB: {path}')
    # Frozen exports only. Refuse live databases instead of creating a WAL/SHM.
    with closing(sqlite3.connect(path.absolute().as_uri() + '?mode=ro&immutable=1', uri=True)) as db:
        require(db.execute('PRAGMA integrity_check').fetchall() == [('ok',)], f'integrity: {path}')
        require(db.execute("SELECT 1 FROM sqlite_master WHERE type='table' LIMIT 1").fetchone(),
                f'empty database: {path}')
    return doc


def verify(device, ap, cp):
    original = symbols(ap)
    observed = symbols(cp)
    stock_cp = symbols(checked_path(cp, 'stock'))
    archive = 'fx30-601-files.zip'
    capture = manifest(device, 'verified_sha256', {'files.tsv', 'links.tsv', archive})
    require((capture['model'], capture['firmware']) == ('ILME-FX30', '6.01'), 'unexpected firmware')
    require(capture['stock_index_sha256'] == original['sha256']['files.tsv'], 'stock catalog mismatch')
    stock = {r['path']: r for r in table(ap, 'files.tsv')}
    require(stock_cp['image']['variant'] == 'stock' and
            stock_cp['image']['sha256'] == stock['cp/cpapp-b.bin']['sha256'], 'wrong stock CP catalog')
    files = table(device, 'files.tsv')
    names = [r['path'][1:] for r in files]
    require(len(names) == len(set(names)) == capture['files'], 'inconsistent device inventory')
    require(len({r['local'].casefold() for r in files}) == len(files), 'local case collision')
    total = alternates = 0
    differences = []
    cp_seen = False
    with zipfile.ZipFile(checked_path(device, archive)) as z:
        require(z.namelist() == names, 'ZIP inventory mismatch')
        for row, name in zip(files, names):
            local = row['local']
            require(row['path'] == '/' + name and local in ('files/' + name, 'case-variants/' + name),
                    f'inconsistent device path: {name}')
            alternates += local.startswith('case-variants/')
            size, expected = int(row['bytes']), row['sha256']
            check_file(device, local, expected, size)
            require(z.getinfo(name).file_size == size, f'ZIP size mismatch: {name}')
            with z.open(name) as fp:
                require(digest(fp) == expected, f'ZIP content mismatch: {name}')
            total += size
            source = stock.get(name) or stock['root/' + name]
            same = expected == source['sha256']
            require(row['stock_sha256'] == source['sha256'] and row['stock_match'] == str(int(same)),
                    f'stock comparison mismatch: {name}')
            if not same:
                differences.append(row['path'])
            if name == 'cp/cpapp-b.bin':
                cp_seen = True
                require((observed['image']['sha256'], observed['image']['bytes']) == (expected, size),
                        'CP symbols do not describe the device image')
    require(cp_seen and total == capture['bytes'] and alternates == capture['ntfs_alternate_paths'] and
            differences == capture['differences'] and len(files) - len(differences) == capture['stock_matches'],
            'snapshot totals or stock differences changed')
    links = table(device, 'links.tsv')
    matches = 0
    for row in links:  # Never open a recorded device link.
        name = row['path'][1:]
        source = stock.get(name) or stock['root/' + name]
        require(source['symlink'] == row['stock_target'], f'link metadata mismatch: {name}')
        matches += row['target'] == row['stock_target']
    require(matches == capture['link_matches'] and len(links) == sum(capture['links'].values()),
            'link totals changed')
    return dict(device_files=len(files), zip_members=len(names), bytes=total, links=len(links),
                differences=differences, ap_exports=len(original['sha256']), cp_exports=len(observed['sha256']),
                stock_cp_exports=len(stock_cp['sha256']), sqlite_integrity='ok')


def main():
    # Check paths without creating a missing private workspace.
    try:
        result = verify(paths.checked('firmware', 'device', 'fx30_601'),
                        paths.checked('analysis', 'ap', 'fx30_601'),
                        paths.checked('analysis', 'cp', 'fx30_601'))
    except (ValueError, KeyError, TypeError, OSError, sqlite3.Error, csv.Error, zipfile.BadZipFile) as exc:
        print(f'Snapshot verification failed: {exc}', file=sys.stderr)
        return 1
    print(json.dumps(result, sort_keys=True))
    return 0


if __name__ == '__main__':
    sys.exit(main())
