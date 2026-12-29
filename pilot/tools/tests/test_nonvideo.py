import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock
import numpy as np
from PIL import Image
from nonvideo_editor import Engine, DEFAULT, scope_layout
from nonvideo_photo import Filters, Counts, stack, registration, MODES
from nonvideo_sessions import Assist, Recognition, Share, Still, Lut, Shutter, benchmark, wb_result


class NonVideo(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def test_preview(self):
        e = Engine()
        self.addCleanup(e.close)
        self.assertEqual(scope_layout(1000, -4, 200), (300, 0, 340, 188))
        self.assertRaises(ValueError, scope_layout, 0, 0, 500)
        self.assertRaises(ValueError, e.scope, b"bad", 0, 1)
        sample = b"".join(((i * 17 + i // 13) % 1800).to_bytes(2, "little") for i in range(44 * 30 * 4))
        panels = {e.scope(sample, c, m).tobytes() for c in (0, 1) for m in range(1, 5)}
        self.assertEqual(len(panels), 8)
        chart = e.chart()
        self.assertEqual(chart.tobytes(), e.preview(chart, [0] * 8).tobytes())
        for i in range(8):
            for value in (-7, 7):
                params = [0] * 8
                params[i] = value
                self.assertNotEqual(chart.tobytes(), e.preview(chart, params).tobytes())
        self.assertRaises(ValueError, e.preview, chart, [8] * 8)
        presets = [(k, DEFAULT[:]) for k in "ABC"]
        presets[1][1][13] = -25
        data = e.book(presets)
        self.assertEqual(e.load_book(data), presets)
        self.assertRaises(ValueError, e.load_book, b"G2" + data[2:])
        self.assertRaises(ValueError, e.load_book, data[:-1])
        presets[1][1][16] = 0
        self.assertRaises(ValueError, e.book, presets)

    def test_filters(self):
        f = Filters()
        manifest = self.root / "filters.json"
        gamma = self.root / "gamma.bin"
        gamma.write_bytes(bytes(2304))
        manifest.write_text(json.dumps({"custom5": {"gamma": "gamma.bin"}}))
        f.reload(self.root, "Custom5", "FL3")
        self.assertEqual(f.slots, ("Custom5", "FL3"))
        before = f.names
        for bad in ["../foreign.bin", "/bad", "C:/outside", "a\\b", "gamma.bin:other", "missing.bin"]:
            manifest.write_text(json.dumps({"filters": [{"name": "New", "gamma": bad}]}))
            with self.assertRaises((ValueError, OSError)):
                f.reload(self.root, "New")
            self.assertIs(f.names, before)
        manifest.write_text(json.dumps({"filters": [{"name": "New", "gamma": "gamma.bin"}]}))
        gamma.write_bytes(bytes(2303))
        self.assertRaises(ValueError, f.reload, self.root, "New")
        self.assertIs(f.names, before)
        gamma.write_bytes(bytes(2304))
        f.reload(self.root, "New")
        self.assertEqual(f.slots, ("New", "FL3"))

    def test_stack(self):
        files = []
        for i, tone in enumerate((100, 200, 100, 200)):
            files.append(self.root / f"{i}.jpg")
            Image.new("RGB", (32, 32), (tone,) * 3).save(files[-1])
        for mode, value in {
            "average": 150,
            "max": 200,
            "min": 100,
            "multiply": 78,
            "screen": 222,
            "ghost": 150,
            "nd": 150,
            "trails": 200,
            "live-comp": 200,
            "fusion": 136,
        }.items():
            out = self.root / f"{mode}.png"
            group = files if mode == "nd" else files[:2]
            self.assertEqual(stack(group, out, mode), Counts(len(group), len(group), 0, 1))
            with Image.open(out) as im:
                self.assertEqual(im.getpixel((2, 3)), (value,) * 3)
            self.assertRaises(ValueError, stack, group, out, mode)
        self.assertFalse(Counts(76, 0, 76).ready(76))
        out = self.root / "bad.png"
        self.assertRaises(ValueError, stack, [], out)
        self.assertRaises(ValueError, stack, files, out, memory=1)
        self.assertRaises(ValueError, stack, files[:2], out, "nd")
        self.assertRaises(InterruptedError, stack, files, out, cancel=lambda: True)
        self.assertRaises(ValueError, stack, files, out, "handheld")
        Image.new("RGB", (32, 33)).save(files[1])
        stats = Counts()
        self.assertRaises(ValueError, stack, files, out, counts=stats)
        self.assertEqual(stats, Counts(2, 1, 1))
        self.assertFalse(out.exists())

    def test_shifts(self):
        a = np.random.default_rng(4).integers(0, 256, (128, 128), dtype=np.uint8)
        ref = Image.fromarray(a)
        files = []
        for i in range(4):
            im = Image.fromarray(np.roll(a, (i, -i), (0, 1)))
            self.assertEqual(registration(ref, im), (i, -i))
            files.append(self.root / f"{i}.jpg")
            im.save(files[-1], quality=97)
        self.assertEqual(stack(files, self.root / "aligned.png", "handheld").kept, 4)

    def test_still(self):
        lut = Lut()
        s = Still(format="RAW+JPEG")
        shutter = Shutter()
        for a in (0, 1):
            for b in (0, 4):
                self.assertTrue(lut.select(s, {1, 4}, a, b))
        for bad in (
            Still(photo=False),
            Still(looks=True),
            Still(format="RAW"),
            Still(hot=True),
            Still(precapture=True),
            Still(burst=True),
            Still(space=False),
            Still(raw_transition=True),
        ):
            self.assertFalse(lut.select(bad, {1, 4}, 4, 1))
            self.assertEqual(lut, Lut(1, 4))
        self.assertFalse(lut.select(s, {1}, 1, 4))
        lut.observe(s, {1, 4}, ("FL2", "Off"))
        self.assertEqual(lut, Lut())
        for source in ("OPD", "thumbnail", "main-jpeg"):
            self.assertTrue(shutter.event(s, "half") and shutter.event(s, "full"))
            self.assertEqual(shutter.accept(s, source, 4, (640, 480)), source == "main-jpeg")
        self.assertFalse(shutter.accept(s, "main-jpeg", 6, (640, 480)))
        self.assertEqual(shutter.stage, "idle")

    def test_assist(self):
        a = Assist()
        self.assertEqual(a.update("a", 1, 1, (0, 0), True)[1], "green")
        self.assertEqual(a.update("a", 2, 2, (1, 1), True)[0], (0.25, 0.25))
        self.assertIsNone(a.update("a", 300, 2, (1, 1), True))
        self.assertEqual(a.update("b", 300, 300, (1, 1), True)[1], "red")
        r = Recognition("human", {"bird", "human"}, {"human", "bird", "train"}, 500)

        def tick(t, lock=False, trigger=True):
            return r.tick(t, photo=True, trigger=trigger, locked=lock)

        self.assertEqual(
            [tick(0), tick(499), tick(500, True), tick(501), tick(502, trigger=False)],
            ["bird", "bird", "bird", "human", "human"],
        )
        stock = (1, 1)
        for result, time in ((None, 0), ((1, 2), 101), ((1, 5), 99), ((1, float("nan")), 2)):
            self.assertIs(
                wb_result(stock, result, size=9, expected=9, elapsed=time, deadline=100, bounds=(0.1, 4)),
                stock,
            )

    def test_share(self):
        share = Share()
        options = dict(online=True, sdb=False, ftp=False, editing=False)
        for key in options:
            self.assertFalse(share.confirm(share.select(8, "phone"), 8, **{**options, key: not options[key]}))
        req = share.select(8, "phone")
        self.assertTrue(share.confirm(req, 8, **options))
        self.assertFalse(share.confirm(req, 8, **options))
        share.observe(9, True)
        self.assertIsNone(share.active)
        share.select(8, "phone")
        share.observe(8, False)
        self.assertIsNone(share.pending)

    def test_benchmark(self):
        fs = Mock()
        self.assertIsNone(benchmark(fs, 1, "BENCH 2"))
        fs.create_exclusive.assert_not_called()
        fs.ready.return_value = False
        self.assertIsNone(benchmark(fs, 1, "BENCH 1"))
        fs.create_exclusive.assert_not_called()
        fs.ready.return_value = True
        fs.create_exclusive.return_value = None
        self.assertIsNone(benchmark(fs, 1, "BENCH 1"))
        fs.remove_owned.assert_not_called()
        fs.create_exclusive.return_value = "ours"
        fs.ready.side_effect = [True, True, False]
        fs.write.return_value = 65536
        self.assertIsNone(benchmark(fs, 1, "BENCH 1"))
        fs.remove_owned.assert_called_once_with("ours")
        fs.ready.side_effect = None
        fs.clock.side_effect = [0, 2]
        self.assertEqual(benchmark(fs, 1, "BENCH 1", 65536), 32768)


if __name__ == "__main__":
    unittest.main()
