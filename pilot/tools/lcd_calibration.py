"""Offline LCD tone-response calibration. Not a camera register or SD profile."""
import argparse
import json
from pathlib import Path
import numpy as np
from PIL import Image


def fit(samples):
    # code = 8-bit drive; R/G/B = measured luminance of isolated primary ramps.
    a = np.asarray(samples, dtype=float)
    if (a.ndim != 2 or a.shape[1] != 4 or len(a) < 5 or not np.isfinite(a).all()
            or (a < 0).any() or a[0, 0] != 0 or a[-1, 0] != 255
            or (np.diff(a, axis=0) <= 0).any() or (a[:, 0] % 1).any()):
        raise ValueError('Need >=5 strictly increasing code,R,G,B rows covering 0..255')
    measured = (a[:, 1:] - a[0, 1:]) / (a[-1, 1:] - a[0, 1:])
    x = np.linspace(0, 1, 256)
    linear = np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055)**2.4)
    return np.rint([np.interp(linear, channel, a[:, 0]) for channel in measured.T]).astype('uint8')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('measurements', type=Path, help='CSV header code,R,G,B; luminance in cd/m²')
    parser.add_argument('output', type=Path)
    parser.add_argument('--preview', type=Path, help='sRGB source image')
    args = parser.parse_args()
    with args.measurements.open(encoding='utf-8-sig') as stream:
        if stream.readline().strip() != 'code,R,G,B':
            parser.error('expected code,R,G,B')
        lut = fit(np.loadtxt(stream, delimiter=','))
    args.output.mkdir(parents=True, exist_ok=False)
    profile = {'target':'sRGB transfer', 'preview_only':True, 'channels':'RGB', 'lut':lut.tolist()}
    (args.output/'tone-preview.json').write_text(json.dumps(profile), encoding='utf8')
    (args.output/'lcd-rgb8.bin').write_bytes(lut.tobytes())
    if args.preview:
        with Image.open(args.preview) as image:
            image.convert('RGB').point(lut.flatten().tolist()).save(args.output/'corrected.png')


if __name__ == '__main__':
    main()
