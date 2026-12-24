#!/usr/bin/env python3
"""Mirror engine for sync-wsl.sh — no rsync needed.

Text files compare/copy LF-normalized: the Windows checkout is CRLF while
the WSL build copy must be LF (shell scripts require it).  Binary files
(null-byte probe, same heuristic as git) copy raw.  Every write is verified
immediately — /mnt bridge copies are never trusted blind.

Env: SRC, DST, DRY=1 for dry-run, DELETE=1 to prune dst-only files.
"""
import os
import hashlib
import sys

src, dst = os.environ['SRC'], os.environ['DST']
dry = os.environ.get('DRY') == '1'
delete = os.environ.get('DELETE') == '1'
SKIP_DIRS = {'.git', 'prebuilt', '__pycache__', '.stage'}


def payload(path):
    with open(path, 'rb') as f:
        data = f.read()
    if b'\x00' in data[:8192]:
        return data
    return data.replace(b'\r\n', b'\n')


def digest(path):
    return hashlib.sha256(payload(path)).hexdigest()


def tree(root):
    out = {}
    for base, dirs, files in os.walk(root):
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
        for name in files:
            if name.endswith('.o'):
                continue
            full = os.path.join(base, name)
            out[os.path.relpath(full, root)] = full
    return out


s, d = tree(src), tree(dst)
copied = deleted = 0
for rel, sp in sorted(s.items()):
    dp = os.path.join(dst, rel)
    if rel in d and digest(sp) == digest(d[rel]):
        continue
    if dry:
        print('copy', rel)
        copied += 1
        continue
    os.makedirs(os.path.dirname(dp), exist_ok=True)
    blob = payload(sp)
    with open(dp, 'wb') as f:
        f.write(blob)
    with open(dp, 'rb') as f:
        if f.read() != blob:
            print('MISMATCH after copy:', rel, file=sys.stderr)
            sys.exit(1)
    print('copy', rel)
    copied += 1

if delete:
    for rel in sorted(set(d) - set(s)):
        if dry:
            print('delete', rel)
            deleted += 1
            continue
        os.unlink(os.path.join(dst, rel))
        print('delete', rel)
        deleted += 1
        base = os.path.dirname(os.path.join(dst, rel))
        while base != dst and not os.listdir(base):
            os.rmdir(base)
            base = os.path.dirname(base)

print('sync ok: %d copied, %d deleted%s' % (copied, deleted, ' (dry-run)' if dry else ''))
