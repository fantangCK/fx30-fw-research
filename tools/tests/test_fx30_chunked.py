import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import fx30_chunked

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
import fx30

PACKAGE = ROOT / "ramfx" / "release" / "fx30-6.01-ramfx-formal"
MODULE_SHA256 = "2824bea550a8dc330114ced43b51e6c762046c1118bef3bd79bef86fcdd27320"
TRIGGER_SHA256 = "a6c3611f9cc2f5391e9b135b16e699f66130acbe76c2a6cca6fd868addf3e546"


class ChunkedPackageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.package = fx30_chunked.load_package(PACKAGE)

    def test_formal_is_default_and_explicit_override_is_preserved(self):
        self.assertEqual(fx30.selected_ramfx_package(), PACKAGE)
        self.assertEqual(fx30.selected_ramfx_package('custom'), Path('custom'))
        self.assertEqual(self.package.module_sha256, MODULE_SHA256)
        self.assertEqual(self.package.trigger_sha256, TRIGGER_SHA256)
        self.assertEqual([len(part.data) for part in self.package.parts], [61440, 61440, 27480])
        self.assertEqual(b"".join(part.data for part in self.package.parts), self.package.module)

    def test_incomplete_or_mismatched_reports_cannot_pass(self):
        result = fx30_chunked.canned_trigger_result(self.package)
        for before, after in [(b'== done', b''), (b'6.01', b'6.00'), (b'parts 3', b'parts 1'),
                              (b'bytes 150360', b'bytes 1'), (MODULE_SHA256.encode(), b'wrong'),
                              (b'module_result present', b'module_result missing')]:
            with self.subTest(before=before), patch.object(fx30_chunked, 'canned_trigger_result', return_value=result.replace(before, after)):
                session, _, _ = fx30_chunked.simulate(self.package)
                self.assertNotEqual(fx30_chunked.print_outcome(session, Mock()), 0)
        session, _, _ = fx30_chunked.simulate(self.package)
        self.assertEqual(fx30_chunked.print_outcome(session, Mock()), 0)
        session.results[fx30_chunked.WHICH]['module_result']['complete'] = False
        self.assertNotEqual(fx30_chunked.print_outcome(session, Mock()), 0)

    def test_export_repeated_and_conflict_preserves_destination(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(fx30, 'load_ramfx_chunked', return_value=0):
            dest = Path(tmp) / 'export'
            fx30.export_ramfx(dest)
            fx30.export_ramfx(dest)
            module = dest / 'ramfx-menu.so'
            module.write_bytes(b'keep this data')
            with self.assertRaises(ValueError):
                fx30.export_ramfx(dest)
            self.assertEqual(module.read_bytes(), b'keep this data')

    def test_formal_pins_cannot_be_replaced_by_sidecars(self):
        with (patch.object(fx30_chunked, 'FORMAL_HASHES', ('0' * 64, TRIGGER_SHA256)),
              self.assertRaisesRegex(SystemExit, 'pinned release')):
            fx30_chunked.load_package(PACKAGE)

    def test_full_selftest(self):
        fx30_chunked.selftest(self.package)

    def test_guard_refusals(self):
        self.assertEqual(len(fx30_chunked.refusals(self.package)), 6)

    def test_simulated_remove_only(self):
        files = {part.path.decode(): part.data for part in self.package.parts}
        files[fx30_chunked.kit()[1].LIB_PATH.decode()] = self.package.trigger
        _session, sim, stopped = fx30_chunked.simulate(self.package, files=files, remove_only=True)
        self.assertIsNone(stopped)
        self.assertFalse(any(path.startswith("/tmp/jiritsu") for path in sim.fs))


class ArchivedPackageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if __package__:
            from .ramfx_test_archive import extract_fixture
        else:
            from ramfx_test_archive import extract_fixture
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        names = ['fx30-6.01-' + tag for tag in ('r7-chunked', 'r8-chunked', 'r8-pb4', 'r8-pb-test2')]
        extract_fixture(tmp.name, '5e9f390661cd1909e04f88b243c7499940d91243',
                        *('ramfx/prebuilt/' + name for name in names))
        cls.folder = Path(tmp.name) / 'ramfx' / 'prebuilt' / names[0]
        cls.package = fx30_chunked.load_package(cls.folder)

    def test_package_pins_exact_r7_and_trigger(self):
        self.assertEqual(self.package.module_sha256, "957e69a6c602e2cc1a77b45f9c95b84c8f5d852b6dfa58a70aaf429eb33a4844")
        self.assertEqual(self.package.trigger_sha256, "a35eba6a86764d955a1a44fd599b2dc93fe178e0233346423f560304f5df64dd")
        self.assertEqual([len(part.data) for part in self.package.parts], [61440, 51504])
        self.assertEqual(b"".join(part.data for part in self.package.parts), self.package.module)

    def test_r8_package(self):
        package = fx30_chunked.load_package(self.folder.with_name("fx30-6.01-r8-chunked"))
        self.assertEqual(package.module_sha256, "0ea9dda85b2e10c7fe33a009d9b67a921a983f049080cc6747861e9675cb5c49")
        self.assertEqual(package.trigger_sha256, "bb80e66086db515845d11f186e975fbd13ed55f5b644b49157e2b8b130ee2cde")
        self.assertEqual(b"".join(part.data for part in package.parts), package.module)
        fx30_chunked.selftest(package)

    def test_r8_pb4_release(self):
        pkg = fx30_chunked.load_package(self.folder.with_name("fx30-6.01-r8-pb4"))
        self.assertEqual(pkg.module_sha256, "29efba323bc821eff7de5007527b37b989b1ef1cf3cf429d10c0aa15584591e0")
        self.assertEqual(pkg.trigger_sha256, "288b2cce4d1628f47b3a9789b8e8f055e1b37d956eea876d158cbee938f15485")
        self.assertIn(b"4K OG+PB", pkg.module)
        self.assertIn(b"5.7K OG Beta", pkg.module)
        for label in (b"5.7K OG+PB", b"Diagnostics", b"Trace", b"RAMFX_PB", b"PB-E", b"Last Error"):
            self.assertNotIn(label, pkg.module)
        fx30_chunked.selftest(pkg)

    def test_pb_test2(self):
        pkg = fx30_chunked.load_package(self.folder.with_name("fx30-6.01-r8-pb-test2"))
        self.assertEqual(pkg.module_sha256, "03b1814adeb95acdf1c9a58d57c24390c34b965ddee050a84623641ce6bf455d")
        self.assertEqual(pkg.trigger_sha256, "a03633986da11e0731d8947a5c0afc37261161c89440d21a742e01b3eb9edb32")
        self.assertIn(b"PB Test 2", pkg.module)
        fx30_chunked.selftest(pkg)

if __name__ == "__main__":
    unittest.main()
