"""Read retired RAMFX fixtures from local Git, never from the live release tree."""
import io
import os
import subprocess
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def extract_fixture(dest, revision, *paths):
    env = os.environ.copy()
    env['GIT_NO_LAZY_FETCH'] = '1'
    try:
        check = subprocess.run(['git', 'cat-file', '-e', revision], cwd=ROOT, env=env, stderr=subprocess.PIPE, check=False)
    except FileNotFoundError:
        raise unittest.SkipTest('Historical RAMFX tests need local Git') from None
    if check.returncode not in (0, 1) and (ROOT / '.git').exists():
        check.check_returncode()
    if check.returncode:
        raise unittest.SkipTest(f'Historical RAMFX fixture unavailable in this checkout: {revision}')
    archive = subprocess.check_output(['git', 'archive', '--format=zip', revision, '--', *paths], cwd=ROOT, env=env)
    with zipfile.ZipFile(io.BytesIO(archive)) as zf:
        zf.extractall(dest)
