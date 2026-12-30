"""Audit Pilot's private workspace without creating, following or deleting anything."""
import argparse
from collections import defaultdict
import csv
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import sys
import time

if __name__ == '__main__':
    sys.dont_write_bytecode = True
if __package__:
    from . import local_paths as paths
else:
    import local_paths as paths

LARGE = 1024 * 1024
WEEK = 7 * 86400
PROTOCOL = {'README.md', 'README.txt', 'SHA256SUMS', 'cpapp-b.bin'}
REF = re.compile(r'(?<![\w-])(?:pilot/|\.\./|\$root/|\$pilot/)?local/([\w./-]+)')


def sha(path):
    with path.open('rb') as stream:
        digest = hashlib.sha256()
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
        return digest.hexdigest()


def valid_file(name, parts=()):
    # Filenames consumed by the existing flash/restore protocol cannot be normalized.
    if parts[:2] == ['device', 'flash'] and name in {
        'active-plan.json', 'last-ap-prepare-state.json', 'cp-preflight.json',
        'fx30-patch-runtime.json', 'appFw.before.so', 'pilot-runtime-state.json',
        'firmware-state.json', 'preflight-report.json',
    }:
        return True
    if parts[:2] == ['device', 'state'] and name in {'cp-device-state.json', 'device-state.json'}:
        return True
    if name in PROTOCOL:
        return True
    stem, *suffixes = name.split('.')
    try:
        paths.component(stem)
    except ValueError:
        return False
    return all(re.fullmatch('[a-z0-9_]+', s) for s in suffixes)


def sources(pilot):
    for file in (pilot.parent/'fx30.py', pilot.parent/'tools/fx30_i18n.py',
                 pilot/'README.md', pilot/'sd.md', pilot/'docs/local-workspace.md',
                 pilot/'docs/ap-symbols-fx30.md', pilot/'docs/cp-symbols-fx30.md'):
        if not paths.is_link(file.parent) and not paths.is_link(file) and file.is_file():
            yield file
    for folder in (pilot, pilot/'modules', pilot/'tools', pilot/'local/tools'):
        if not folder.is_dir() or paths.is_link(folder):
            continue
        for base, dirs, files in os.walk(folder):
            dirs[:] = [d for d in dirs if folder != pilot and d != '__pycache__'
                       and not paths.is_link(Path(base)/d)]
            for name in files:
                p = Path(base)/name
                if p.suffix in {'.py', '.ps1', '.sh', '.cmd', '.c', '.h', '.inc'} and not paths.is_link(p):
                    yield p


def audit(root=None, references=None, now=None):
    root = paths.LOCAL_ROOT if root is None else Path(root)
    now = time.time() if now is None else now
    result = dict(files=0, directories=0, bytes=0, issues=[], warnings=[], duplicates=[])
    issues, warnings = result['issues'], result['warnings']
    if paths.is_link(root) or (root.exists() and not root.is_dir()):
        issues.append('unsafe local root')
        return result
    migration = root/'archive/migration'
    if any(paths.is_link(p) for p in (root/'archive', migration)):
        issues.append('unsafe migration directory')
        return result
    approved, retired, protected = {}, set(), set()
    mapping = migration/'path_mapping.tsv'
    pending = migration/'pending_migrations.json'
    for file in (mapping, pending):
        if paths.is_link(file):
            issues.append(f'unsafe metadata: {file.name}')
            return result
    if mapping.is_file():
        with mapping.open(encoding='utf-8-sig', newline='') as f:
            for row in csv.DictReader(f, delimiter='\t'):
                old, new = row['original'], row['new']
                if old != new:
                    retired.add(old)
                if new:
                    approved[new] = row.get('final_sha256') or row['sha256']
    if pending.is_file():
        entries = json.loads(pending.read_text(encoding='utf-8-sig'))
        if isinstance(entries, dict) and entries.get('conflicts'):
            issues.append('unresolved migration conflicts')
        for entry in entries if isinstance(entries, list) else entries['pending']:
            name = entry['original']
            if entry.get('approved') and entry.get('reason'):
                protected.add(name)
                warnings.append('approved pending: ' + name)
            else:
                issues.append('pending: ' + name)
    sizes = defaultdict(list)
    required_dirs = {str(p) for n in approved for p in PurePosixPath(n).parents}
    def walk(folder):
        for p in folder.iterdir():
            rel = p.relative_to(root).as_posix()
            parts = rel.split('/')
            if paths.is_link(p):
                issues.append('link/reparse: ' + rel)
                continue
            if rel in protected:
                continue  # Another owner is still working here; never descend.
            info = p.stat()
            directory = p.is_dir()
            result['directories' if directory else 'files'] += 1
            if not directory:
                result['bytes'] += info.st_size
            if len(parts) == 1:
                if not (p.name in paths.CATEGORIES if directory else p.name == 'README.md'):
                    issues.append('unmanaged root entry: ' + rel)
                    continue
            temp = parts[0] == 'temp'
            if directory:
                if temp and len(parts) >= 4 and now - info.st_mtime > WEEK:
                    issues.append('expired temp (review activity first): ' + rel)
                if not temp:
                    try:
                        paths.component(p.name)
                    except ValueError:
                        if rel not in required_dirs:
                            issues.append('invalid directory: ' + rel)
                walk(p)
            elif not temp:
                if not p.is_file():
                    issues.append('not a regular file: ' + rel)
                    continue
                if p.suffix.lower() in {'.tmp', '.pyc', '.part', '.lnk', '.swp'} or p.name.endswith('~'):
                    issues.append('temporary/shortcut file: ' + rel)
                elif not valid_file(p.name, parts) and (rel not in approved or sha(p) != approved[rel]):
                    issues.append('invalid filename: ' + rel)
                if info.st_size and (info.st_size >= LARGE or parts[0] == 'firmware' or p.suffix == '.bin'):
                    sizes[info.st_size].append((rel, p))
    if root.exists():
        walk(root)
    for size, group in sizes.items():
        if len(group) < 2:
            continue
        by_hash = defaultdict(list)
        for rel, p in group:
            by_hash[sha(p)].append(rel)
        for digest, names in by_hash.items():
            if len(names) < 2:
                continue
            preserved = all(approved.get(n) == digest for n in names)
            result['duplicates'].append(dict(bytes=size, sha256=digest, paths=sorted(names), preserved=preserved))
            if not preserved:
                issues.append('unreviewed duplicate: ' + ', '.join(sorted(names)))
    # Check current source, not frozen reports or optional private inputs on clean checkouts.
    if references is None:
        references = sources(root.parent)
    for file in references:
        text = file.read_text(encoding='utf-8-sig', errors='replace').replace('\\', '/')
        for m in REF.finditer(text):
            ref = m[1].rstrip('/')
            parts = PurePosixPath(ref).parts
            if not parts:
                continue
            if '..' in parts or ref.startswith('/') or parts[0] not in (*paths.CATEGORIES, 'README.md'):
                issues.append(f'invalid reference: {file.name}: {ref}')
            elif ref in retired and ref not in approved and ref != 'README.md':
                issues.append(f'retired reference: {file.name}: {ref}')
            elif (ref in approved or ref in required_dirs or (file.suffix != '.md' and root.exists() and
                  parts[0] in ('firmware', 'analysis', 'tools') and PurePosixPath(ref).suffix in
                  ('.py', '.sh', '.ps1', '.sqlite3', '.bin', '.tsv'))) and not (root/ref).exists():
                issues.append(f'missing input: {file.name}: {ref}')
    return result


def main(argv=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--strict', action='store_true', help='return 1 for unapproved violations')
    cli.add_argument('--report', action='store_true', help='emit JSON to stdout')
    args = cli.parse_args(argv)
    try:
        result = audit()
    except (OSError, ValueError, KeyError, TypeError, csv.Error) as e:
        print(f'Cannot audit workspace: {e}', file=sys.stderr)
        return 2
    if args.report:
        print(json.dumps(result, indent=2, ensure_ascii=True))
    else:
        print('{directories} directories, {files} files, {bytes} bytes'.format(**result))
        print(f"{len(result['duplicates'])} duplicate groups; {len(result['issues'])} violations")
        for message in result['issues'] + result['warnings']:
            print(message)
    return int(args.strict and bool(result['issues']))


if __name__ == '__main__':
    sys.exit(main())
