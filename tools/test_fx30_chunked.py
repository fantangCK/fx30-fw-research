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
