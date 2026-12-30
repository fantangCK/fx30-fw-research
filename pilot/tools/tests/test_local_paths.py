"""Synthetic, device-free Pilot workspace regression tests."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import stat
import tempfile
import unittest
from unittest.mock import patch

try:
    from .. import check_local_layout as check, local_paths as paths
except ImportError:
    import check_local_layout as check
    import local_paths as paths


class WorkspaceTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / 'local'
        mock = patch.object(paths, 'LOCAL_ROOT', self.root)
        mock.start()
        self.addCleanup(mock.stop)

    def test_clean_checkout(self):
        self.assertFalse(check.audit()['issues'])
        self.assertFalse(self.root.exists())
        self.root.mkdir()
        (self.root.parent/'README.md').write_text('pilot/' + 'local' + '/analysis/ap/optional.sqlite3')
        self.assertFalse(check.audit()['issues'])

    def test_invalid_names_and_traversal(self):
        for name in ('..', '.', '', 'X:', 'x/y', 'x\\y', '/abs', 'a-b', 'nul', 'COM1',
                     '中文', 'tmp123', 'trace_20261230', 'capture_wtxogi8l', 'test_final2'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                paths.experiment_dir('photo', name)
        with self.assertRaises(ValueError):
            paths.allocate_run(self.root.parent)
        self.assertFalse(self.root.exists())

    def test_link_ancestor(self):
        target = paths.build_dir('current')
        with patch.object(paths, 'is_link', side_effect=lambda p: p == target):
            with self.assertRaises(ValueError):
                paths.checked('build', 'current', 'outside', create=True)
            self.assertTrue(check.audit()['issues'])
        self.assertFalse((target/'outside').exists())

    def test_existing_and_concurrent(self):
        parent = paths.module_dir('usbssd', 'results') / 'host_detection'
        (parent/'run_003').mkdir(parents=True)
        with ThreadPoolExecutor(8) as pool:
            runs = list(pool.map(lambda _: paths.experiment_dir('usbssd', 'host_detection'), range(24)))
        self.assertEqual(set(runs), {parent/f'run_{i:03d}' for i in range(4, 28)})
        self.assertTrue(all(r.is_dir() for r in runs))
        self.assertFalse(check.audit()['issues'])

    def test_device_runs_and_versions(self):
        for reserve in (paths.deployment_dir, paths.backup_dir):
            first = reserve('usbssd', '0.5.7')
            self.assertEqual(first.parent.name, 'v0_5_7')
            self.assertEqual(reserve('usbssd', 'v0_5_7').name, 'run_002')
        self.assertEqual(paths.firmware_dir('device', 'fx30', '6.01').name, 'fx30_601')
        self.assertEqual(paths.analysis_dir('cp', 'fx30', '601').name, 'fx30_601')

    def test_readonly_collision_and_active_temp(self):
        p = paths.log_dir('tests')/'sample'
        p.write_bytes(b'original')
        p.chmod(stat.S_IREAD)
        self.addCleanup(p.chmod, stat.S_IREAD | stat.S_IWRITE)
        with self.assertRaises(ValueError):
            paths.checked('logs', 'tests', 'sample', create=True)
        with paths.temporary_dir('photo', 'decode') as active:
            (active/'data.tmp').touch()
            self.assertFalse(check.audit()['issues'])
            os.utime(active, (1, 1))
            self.assertTrue(check.audit()['issues'])
            self.assertTrue((active/'data.tmp').is_file())
        self.assertFalse(active.exists())
        self.assertEqual(p.read_bytes(), b'original')

    def test_invalid_entries_duplicates_references_and_exit(self):
        d = paths.firmware_dir('device', 'fx30', '601')
        for name in ('one.bin', 'two.bin', 'bad-name.txt', 'data.tmp'):
            (d/name).write_bytes(b'test')
        (self.root/'loose.zip').touch()
        (self.root/'untracked').mkdir()
        source = self.root.parent/'test.py'
        source.write_text('pilot/' + 'local' + '/retired-path/file')
        report = check.audit(references=[source])
        self.assertGreaterEqual(len(report['issues']), 6)
        self.assertEqual(len(report['duplicates']), 1)
        with patch('builtins.print'):
            self.assertEqual(check.main([]), 0)
            self.assertEqual(check.main(['--strict', '--report']), 1)

    def test_missing_input_and_escape(self):
        paths.log_dir('tests')
        source = self.root.parent/'consumer.py'
        source.write_text('pilot/' + 'local' + '/analysis/ap/missing.sqlite3\n'
                          'pilot/' + 'local' + '/logs/../../outside')
        self.assertEqual(len(check.audit(references=[source])['issues']), 2)

    def test_pending_protection(self):
        folder = paths.archive_dir('migration', 'staging').parent
        p = folder/'pending_migrations.json'
        active = self.root/'active-lab'
        active.mkdir()
        (active/'data.tmp').touch()
        p.write_text(json.dumps([dict(original=active.name, approved=True, reason='in use')]))
        report = check.audit()
        self.assertFalse(report['issues'])
        self.assertTrue(report['warnings'])
        self.assertTrue((active/'data.tmp').is_file())
        p.write_text(json.dumps([dict(original=active.name)]))
        self.assertTrue(check.audit()['issues'])
