"""Offline regression for RAMFX part splitting. No camera, no USB, no service session."""

import hashlib
import json
import tempfile
import unittest
from pathlib import Path

import fx30_parts as parts

ROOT = Path(__file__).resolve().parent.parent
FORMAL = ROOT / "ramfx" / "release" / "fx30-6.01-ramfx-formal" / "ramfx-menu.so"


def pattern(size):
    return bytes((i * 131 + 7) & 0xFF for i in range(size))


class PartsTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.src = pattern(parts.LIMIT + 2080)
        self.folder = parts.export_parts(self.root, self.src)

    def snapshot(self, folder):
        return {p.name: p.read_bytes() for p in folder.iterdir()}

    def test_size_boundaries(self):
        for size in (1, parts.LIMIT - 1, parts.LIMIT, parts.LIMIT + 1, parts.LIMIT * parts.MAX_PARTS):
            data = pattern(size)
            self.assertEqual(parts.dry_run(data), data)
        for size in (0, parts.LIMIT * parts.MAX_PARTS + 1):
            with self.assertRaises(ValueError):
                parts.plan(bytes(size))

    def test_plan_describes_every_part(self):
        plan = parts.plan(self.src)
        self.assertEqual([p["bytes"] for p in plan["parts"]], [parts.LIMIT, 2080])
        self.assertEqual(plan["sha256"], hashlib.sha256(self.src).hexdigest())
        joined = b"".join(self.src[i * parts.LIMIT:(i + 1) * parts.LIMIT] for i in range(2))
        self.assertEqual(joined, self.src)

    def test_formal_package_splits_into_pinned_parts(self):
        data = FORMAL.read_bytes()
        plan = parts.plan(data)
        self.assertEqual([p["bytes"] for p in plan["parts"]], [61440, 61440, 27480])
        self.assertEqual(parts.dry_run(data), data)

    def test_read_back_accepts_untouched_folder(self):
        self.assertEqual(parts.read_back(self.folder, self.src), self.src)

    def test_corruption_is_detected(self):
        def damage(folder, name):
            target = folder / "ramfx-00.part"
            body = target.read_bytes()
            if name == "missing":
                target.unlink()
            elif name == "short":
                target.write_bytes(body[:-1])
            elif name == "long":
                target.write_bytes(body + b"x")
            elif name == "flipped":
                target.write_bytes(bytes([body[0] ^ 1]) + body[1:])
            else:
                (folder / "residue.bin").write_bytes(b"private")

        for name in ("missing", "short", "long", "flipped", "extra file"):
            with self.subTest(name):
                parent = self.root / name.replace(" ", "_")
                parent.mkdir()
                folder = parts.export_parts(parent, self.src)
                damage(folder, name)
                with self.assertRaises(ValueError):
                    parts.read_back(folder, self.src)

    def test_manifest_tampering_is_rejected(self):
        manifest = self.folder / "manifest.json"
        good = json.loads(manifest.read_bytes())
        tampers = {
            "integer flag": lambda j: j.update(lab_only=1),
            "float size": lambda j: j.update(bytes=float(j["bytes"])),
            "reordered": lambda j: j["parts"].reverse(),
            "duplicated": lambda j: j["parts"].append(j["parts"][0]),
            "traversal": lambda j: j["parts"][0].update(name="../outside"),
            "foreign sha": lambda j: j.update(sha256="0" * 64),
        }
        for name, tamper in tampers.items():
            with self.subTest(name):
                data = json.loads(json.dumps(good))
                tamper(data)
                manifest.write_text(json.dumps(data))
                with self.assertRaises(ValueError):
                    parts.read_back(self.folder, self.src)
                manifest.write_text(json.dumps(good))
        self.assertEqual(parts.read_back(self.folder, self.src), self.src)

    def test_duplicate_json_key_is_rejected_even_when_last_value_matches(self):
        manifest = self.folder / "manifest.json"
        manifest.write_bytes(b'{"sha256":"wrong",' + manifest.read_bytes()[1:])
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            parts.read_back(self.folder, self.src)

    def test_export_never_overwrites_a_mismatched_folder(self):
        target = self.folder / "ramfx-00.part"
        target.write_bytes(b"private")
        before = self.snapshot(self.folder)
        with self.assertRaises(ValueError):
            parts.export_parts(self.root, self.src)
        self.assertEqual(before, self.snapshot(self.folder))

    def test_no_partial_folder_left_behind(self):
        bad = pattern(parts.LIMIT + 5)
        other = self.root / "fresh"
        other.mkdir()
        staged = parts.export_parts(other, bad)
        self.assertEqual(parts.read_back(staged, bad), bad)
        self.assertEqual(sorted(p.name for p in other.iterdir()), ["ramfx-parts"])

    def test_ct6_simulator_round_trip(self):
        try:
            import fx30_ramfx_menu  # noqa: F401
            from fx30_ramfx_menu import KIT_CT6
        except ImportError:
            self.skipTest("fx30_ramfx_menu unavailable")
        if not KIT_CT6.exists():
            self.skipTest("CT6 kit not present")
        data = parts.dry_run(FORMAL.read_bytes())
        self.assertEqual(parts.simulate_ct6(data), data)


if __name__ == "__main__":
    unittest.main()
