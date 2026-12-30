import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from PIL import Image
from types import SimpleNamespace
from unittest.mock import patch
import local_paths
from usb_capture import Photos, Session, ThermalLog, prune, temperature
from monitor_preview import flash_report, load_lut

class Tests(unittest.TestCase):
    def test_workspace(self):
        with local_paths.temporary_dir('precapture', 'capture_test') as root, \
                patch.object(local_paths, 'LOCAL_ROOT', root):
            args = SimpleNamespace(record=False, topic='usb_capture')
            first, second = Session(args), Session(args)
            self.assertEqual(first.folder, root/'modules'/'precapture'/'results'/'usb_capture'/'run_001')
            self.assertEqual(second.folder.name, 'run_002')
            self.assertEqual(first.photo_folder().name, 'run_001')
            self.assertEqual(first.photo_folder().name, 'run_002')
            args.topic = '../unsafe'
            with self.assertRaises(ValueError):
                Session(args)
            def interrupted():
                (first.spool/'00000000.ts').write_bytes(b'original')
                raise RuntimeError('interrupted')
            with patch.object(first, 'capture', interrupted), self.assertRaisesRegex(RuntimeError, 'interrupted'):
                first.run()
            self.assertEqual((first.folder/'recovery'/'00000000.ts').read_bytes(), b'original')
            self.assertFalse(first.spool.exists())
            with patch.object(second, 'capture', lambda: (second.spool/'00000000.ts').touch()):
                second.run()
            self.assertFalse(second.spool.exists())

    def test_shutter(self):
        p = Photos(seconds=1, limit=6)
        im = Image.new('RGB', (1,1), 'red')
        p.push(0, im)
        self.assertFalse(p.commit(0))
        p.arm(0)
        for t in (0, .8, 1, 1.2): p.push(t, im)
        im.putpixel((0,0), (0,0,0))
        frames = p.commit(1.9)
        self.assertEqual([t for t,_ in frames], [1,1.2])
        self.assertEqual(frames[0][1].getpixel((0,0)), (255,0,0))
        self.assertFalse(p.commit(2))
        for t in (-1, 31):
            p.arm(0); p.push(0, im); self.assertFalse(p.commit(t))
        p.arm(1); p.push(1, im); p.cancel(); self.assertFalse(p.commit(1))
        p.arm(2); p.push(2, Image.new('RGB',(3,1))); self.assertFalse(p.commit(2))

    def test_roll(self):
        with TemporaryDirectory() as d:
            files=[Path(d)/f'{i:08}.ts' for i in range(6)]
            for f in files: f.write_bytes(b'123')
            prune(Path(d), 2, 100)
            self.assertEqual(sorted(Path(d).iterdir()), files[-3:])
            prune(Path(d), 2, 6)
            self.assertEqual(sorted(Path(d).iterdir()), files[-2:])
            with self.assertRaises(BufferError): prune(Path(d), 2, 1)

    def test_data(self):
        self.assertEqual(temperature('info THERMAL_V1 zone=7 mc=42125'), 'Z7 42.1 C')
        self.assertIsNone(temperature('THERMAL_V1 zone=64 mc=42125'))
        self.assertIsNone(temperature('THERMAL_V1 zone=1 mc=150001'))
        self.assertIn('candidate', temperature('THERMAL_CP_V1 source=test confidence=1 cmos_mc=30000 body_mc=-40000 batt_mc=35000'))
        self.assertEqual(flash_report('ILME-FX30', 0x20)['fired_tag'], 'no')
        self.assertEqual(flash_report('ILME-FX30', 1)['ttl'], 'unknown')
        self.assertEqual(flash_report('other', 1)['fired_tag'], 'unknown')
        self.assertEqual(flash_report('ILME-FX30', None)['fired_tag'], 'unknown')
        profile=dict(target='sRGB transfer', preview_only=True, channels='RGB',lut=[list(range(256))]*3)
        self.assertEqual(len(load_lut(profile)),768)
        profile['lut'][0][4]=0
        with self.assertRaises(ValueError): load_lut(profile)

    def test_log_freshness(self):
        with TemporaryDirectory() as d:
            path=Path(d)/'pilot.log'
            path.write_bytes(b'THERMAL_V1 zone=1 mc=10000\n')
            log=ThermalLog(path)
            self.assertIsNone(log.read(0))
            with path.open('ab') as f: f.write(b'THERMAL_V1 zone=2 mc=25000')
            self.assertIsNone(log.read(1))
            with path.open('ab') as f: f.write(b'\n')
            self.assertEqual(log.read(2),'Z2 25.0 C')
            self.assertIsNone(log.read(12))

    def test_media(self):
        import subprocess, shutil, json
        from types import SimpleNamespace
        from usb_capture import command, finish, frames
        if not all(shutil.which(x) for x in ['ffmpeg','ffprobe']):
            self.skipTest('Requires ffmpeg and ffprobe')
        with TemporaryDirectory() as d:
            folder = Path(d)
            source = folder/'source.mkv'
            subprocess.run(['ffmpeg','-v','error','-f','lavfi','-i','testsrc2=s=480x320:r=25',
                            '-f','lavfi','-i','sine=frequency=300','-t','4','-c:v','libx264',
                            '-c:a','aac',str(source)],check=True)
            cmd = command(SimpleNamespace(file=source,audio=None),folder)
            cmd.remove('-re')
            with subprocess.Popen(cmd,stdout=subprocess.PIPE) as proc:
                images = [im.size for im in frames(proc.stdout)]
            self.assertEqual(proc.returncode,0)
            self.assertEqual(set(images),{(768,512)})
            for count in (100,50):
                if count == 50: prune(folder,1)
                output=folder/f'{count}.mkv'
                finish(folder,output)
                info=json.loads(subprocess.check_output(['ffprobe','-v','error','-count_frames',
                    '-show_streams','-show_format','-of','json',str(output)]))
                video,audio=info['streams']
                self.assertEqual(int(video['nb_read_frames']),count)
                self.assertEqual((video['width'],video['height']),(480,320))
                self.assertEqual(audio['codec_name'],'aac')
                self.assertLess(abs(float(audio['start_time'])-float(video['start_time'])),.05)
                self.assertAlmostEqual(float(info['format']['duration']), count/25,delta=.1)
