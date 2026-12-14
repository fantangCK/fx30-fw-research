import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fx30_chunked

PACKAGE = Path(__file__).resolve().parents[1] / "ramfx" / "prebuilt" / "fx30-6.01-r7-chunked"
MODULE_SHA256 = "04e353f0738b6ae6d73f48faa3932df00819c3c57b4c86fc553263dcf84a6e82"
TRIGGER_SHA256 = "37958d2a32ae7f7f1a4f7ab86315bb6d24e6af2c3457543e248a11d04f47cb25"


class ChunkedPackageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.package = fx30_chunked.load_package(PACKAGE)

    def test_package_pins_exact_r7_and_trigger(self):
        self.assertEqual(self.package.module_sha256, MODULE_SHA256)
        self.assertEqual(self.package.trigger_sha256, TRIGGER_SHA256)
        self.assertEqual([len(part.data) for part in self.package.parts], [61440, 14640])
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
