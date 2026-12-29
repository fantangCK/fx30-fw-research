from contextlib import redirect_stdout
from io import StringIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from PIL import Image
from monitor_preview import guide, load_lut, main, render

class MonitorCliTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.image = self.root / 'source.png'
        Image.new('RGB', (120, 80), 'gray').save(self.image)

    def test_preview_does_not_replace_output(self):
        output = self.root / 'sheet.png'
        main([str(self.image), str(output), '--mask', '0'])
        with Image.open(output) as sheet:
            self.assertEqual(sheet.format, 'PNG')
        with self.assertRaises(FileExistsError):
            main([str(self.image), str(output)])

    def test_exif_does_not_write_a_sheet(self):
        out = StringIO()
        with redirect_stdout(out):
            main(['--exif', str(self.image)])
        self.assertEqual(json.loads(out.getvalue())['fired_tag'], 'unknown')
        self.assertEqual(list(self.root.iterdir()), [self.image])

    def test_calibration_outputs_and_overwrite_guard(self):
        samples = self.root / 'samples.csv'
        samples.write_text('code,R,G,B\n' + ''.join(f'{i},{i},{i},{i}\n' for i in (0, 64, 128, 192, 255)))
        dest = self.root / 'new'
        args = ['--calibrate', str(samples), str(dest), '--preview', str(self.image)]
        main(args)
        profile = json.loads((dest / 'tone-preview.json').read_text())
        self.assertEqual(bytes(load_lut(profile)), (dest / 'lcd-rgb8.bin').read_bytes())
        self.assertTrue((dest / 'corrected.png').is_file())
        with self.assertRaises(FileExistsError):
            main(args)


class PreviewTests(unittest.TestCase):
    def test_geometry(self):
        for w,h in [(3840,2560),(5760,3840)]:
            self.assertEqual(guide(w,h,'16:9'),(0,h*5//64,w-1,h-h*5//64-1))
            self.assertEqual(guide(w,h,'9:16'),(w*5//16,0,w-w*5//16-1,h-1))
        with self.assertRaises(ValueError): guide(1920,1280,'0:1')
    def test_levels(self):
        for v,color in [(0,(68,28,130)),(255,(230,35,32))]:
            im=render(Image.new('RGB',(300,200),(v,v,v)))
            self.assertEqual(im.getpixel((1200,240)),color)
            self.assertEqual(im.getpixel((16,558+255-v)),(255,255,255))
    def test_rgb_and_hist(self):
        im=render(Image.new('RGB',(768,512),(255,0,0)))
        for c,y in enumerate([0,255,255]):
            self.assertEqual(im.getpixel((16+c*256,846+y))[c],255)
        self.assertEqual(im.getpixel((816+54*3,846)),(255,255,255))
        self.assertEqual(im.getpixel((816,1101)),(0,0,0))
    def test_thresholds(self):
        for v,color in [(8,(68,28,130)),(9,(36,74,200)),(235,(255,210,0)),(236,(230,35,32))]:
            im=render(Image.new('RGB',(300,200),(v,v,v)))
            self.assertEqual(im.getpixel((1200,240)),color)

if __name__=='__main__': unittest.main()
