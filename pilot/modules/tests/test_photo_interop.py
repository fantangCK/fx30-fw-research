"""Decode real JPEGs saved by test_photo; optional Pillow interop fixture."""
from pathlib import Path
import subprocess
import sys
import tempfile

from PIL import Image


def main(exe):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        sources = [root / f'source-{i}.jpg' for i in range(3)]
        output = root / 'saved'
        output.mkdir()
        im = Image.new('RGB', (1920, 1280))
        for y in range(0, im.height, 32):
            im.paste((y % 256, y // 6, 220), (0, y, im.width, y + 32))
        for i, src in enumerate(sources):
            frame = im.copy()
            x = 100 + i * 600
            frame.paste((250, 20, 40), (x, 300, x + 160, 620))
            frame.save(src, quality=94, progressive=False, subsampling=1)
        subprocess.run([exe, *sources, output, str(im.width), str(im.height)], check=True)
        names = [f'pre-{i:020d}.jpg' for i in range(32, 35)]
        if sorted(f.name for f in output.iterdir()) != names:
            raise ValueError('wrong timestamps, extra or missing files')
        for src, name in zip(sources, names):
            path = output / name
            with Image.open(src) as original, Image.open(path) as saved:
                if path.read_bytes() != src.read_bytes() or saved.tobytes() != original.tobytes():
                    raise ValueError('JPEG order, bytes or decoded pixels changed')
        print('OK: 3 distinct segmented baseline JPEGs, byte and decoded pixel equality; no cancelled, S2-tied or late files')


if __name__ == '__main__':
    main(sys.argv[1])
