import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fx30_chunked

PACKAGE = Path(__file__).resolve().parents[1] / "ramfx" / "prebuilt" / "fx30-6.01-r7-chunked"
MODULE_SHA256 = "957e69a6c602e2cc1a77b45f9c95b84c8f5d852b6dfa58a70aaf429eb33a4844"
TRIGGER_SHA256 = "a35eba6a86764d955a1a44fd599b2dc93fe178e0233346423f560304f5df64dd"


class ChunkedPackageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.package = fx30_chunked.load_package(PACKAGE)

    def test_package_pins_exact_r7_and_trigger(self):
        self.assertEqual(self.package.module_sha256, MODULE_SHA256)
        self.assertEqual(self.package.trigger_sha256, TRIGGER_SHA256)
        self.assertEqual([len(part.data) for part in self.package.parts], [61440, 51504])
        self.assertEqual(b"".join(part.data for part in self.package.parts), self.package.module)

    def test_r8_package(self):
        package = fx30_chunked.load_package(PACKAGE.with_name("fx30-6.01-r8-chunked"))
        self.assertEqual(package.module_sha256, "0ea9dda85b2e10c7fe33a009d9b67a921a983f049080cc6747861e9675cb5c49")
        self.assertEqual(package.trigger_sha256, "bb80e66086db515845d11f186e975fbd13ed55f5b644b49157e2b8b130ee2cde")
        self.assertEqual(b"".join(part.data for part in package.parts), package.module)
        fx30_chunked.selftest(package)

    def test_r8_pb4_release(self):
        pkg = fx30_chunked.load_package(PACKAGE.with_name("fx30-6.01-r8-pb4"))
        self.assertEqual(pkg.module_sha256, "29efba323bc821eff7de5007527b37b989b1ef1cf3cf429d10c0aa15584591e0")
        self.assertEqual(pkg.trigger_sha256, "288b2cce4d1628f47b3a9789b8e8f055e1b37d956eea876d158cbee938f15485")
        self.assertIn(b"4K OG+PB", pkg.module)
        self.assertIn(b"5.7K OG Beta", pkg.module)
        for label in (b"5.7K OG+PB", b"Diagnostics", b"Trace", b"RAMFX_PB", b"PB-E", b"Last Error"):
            self.assertNotIn(label, pkg.module)
        fx30_chunked.selftest(pkg)

    def test_pb_test2(self):
        pkg = fx30_chunked.load_package(PACKAGE.with_name("fx30-6.01-r8-pb-test2"))
        self.assertEqual(pkg.module_sha256, "03b1814adeb95acdf1c9a58d57c24390c34b965ddee050a84623641ce6bf455d")
        self.assertEqual(pkg.trigger_sha256, "a03633986da11e0731d8947a5c0afc37261161c89440d21a742e01b3eb9edb32")
        self.assertIn(b"PB Test 2", pkg.module)
        fx30_chunked.selftest(pkg)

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


if __name__ == "__main__":
    unittest.main()
