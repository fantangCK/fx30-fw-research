"""Synthetic snapshot checks. No private files, device or extraction required."""
import hashlib
import json
from pathlib import Path
import sqlite3
import tempfile
import unittest
import zipfile

try:
    from .. import verify_local_snapshot as audit
except ImportError:  # unittest discover -s pilot/tools
    import verify_local_snapshot as audit


def sha(data):
    return hashlib.sha256(data).hexdigest()


class SnapshotTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.ap, self.cp, self.device = [self.root / n for n in ('ap', 'cp', 'device')]
        for folder in (self.ap, self.cp, self.cp / 'stock'):
            folder.mkdir()
            db = sqlite3.connect(folder / 'symbols.sqlite3')
            try:
                db.execute('CREATE TABLE sample (symbol TEXT)')
            finally:
                db.close()
        image = b'device'
        self.file = self.device / 'files/cp/cpapp-b.bin'
        self.file.parent.mkdir(parents=True)
        self.file.write_bytes(image)
        stock = sha(b'stock')
        (self.ap / 'files.tsv').write_text(f'path\tsha256\ncp/cpapp-b.bin\t{stock}\n', encoding='utf8')
        (self.device / 'files.tsv').write_text(
            'path\tbytes\tsha256\tstock_sha256\tstock_match\tlocal\n'
            f'/cp/cpapp-b.bin\t6\t{sha(image)}\t{stock}\t0\tfiles/cp/cpapp-b.bin\n', encoding='utf8')
        (self.device / 'links.tsv').write_text('path\ttarget\tstock_target\n', encoding='utf8')
        self.archive = self.device / 'fx30-601-files.zip'
        with zipfile.ZipFile(self.archive, 'x') as z:
            z.writestr('cp/cpapp-b.bin', image)
        self.save(self.ap)
        self.save(self.cp / 'stock', image={'variant': 'stock', 'sha256': stock})
        self.save(self.cp, image={'bytes': len(image), 'sha256': sha(image)})
        self.metadata = dict(model='ILME-FX30', firmware='6.01', files=1, bytes=6, stock_matches=0,
                             differences=['/cp/cpapp-b.bin'], links={}, link_matches=0, ntfs_alternate_paths=0,
                             stock_index_sha256=sha((self.ap / 'files.tsv').read_bytes()))
        self.save(self.device, **self.metadata)

    def save(self, folder, **data):
        key = 'verified_sha256' if folder == self.device else 'sha256'
        data[key] = {f.name: sha(f.read_bytes()) for f in folder.iterdir()
                     if f.is_file() and f.name != 'manifest.json'}
        (folder / 'manifest.json').write_text(json.dumps(data), encoding='utf8')

    def run_check(self):
        return audit.verify(self.device, self.ap, self.cp)

    def test_read_only_and_repeatable(self):
        def state():
            return {p: p.stat().st_mtime_ns for p in self.root.rglob('*')}
        before = state()
        self.assertEqual(self.run_check()['device_files'], 1)
        self.assertEqual(self.run_check()['zip_members'], 1)
        self.assertEqual(state(), before)

    def test_file_changed_or_missing(self):
        self.file.write_bytes(b'broken')
        self.assertRaisesRegex(ValueError, 'SHA-256', self.run_check)
        self.file.unlink()
        self.assertRaises(FileNotFoundError, self.run_check)
        self.assertFalse(self.file.exists())

    def test_wrong_zip_member_bytes_even_if_archive_hash_matches(self):
        with zipfile.ZipFile(self.archive, 'w') as z:
            z.writestr('cp/cpapp-b.bin', b'broken')
        self.save(self.device, **self.metadata)
        self.assertRaisesRegex(ValueError, 'ZIP content', self.run_check)

    def test_wrong_cp_catalog(self):
        self.save(self.cp, image={'bytes': 6, 'sha256': sha(b'stock')})
        self.assertRaisesRegex(ValueError, 'CP symbols', self.run_check)

    def test_wrong_stock_catalog(self):
        self.save(self.cp / 'stock', image={'variant': 'stock', 'sha256': sha(b'device')})
        self.assertRaisesRegex(ValueError, 'stock CP', self.run_check)

    def test_active_database(self):
        (self.cp / 'symbols.sqlite3-wal').touch()
        self.assertRaisesRegex(ValueError, 'active or unclean', self.run_check)

    def test_unsafe_member_names(self):
        for name in ('../outside', '/absolute', 'D:/drive', r'..\x', 'aux', 'name:stream', 'foo.'):
            with self.subTest(name=name):
                self.assertRaises(ValueError, audit.checked_path, self.root, name)
