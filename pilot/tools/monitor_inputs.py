"""Read existing Pilot log output, LCD preview LUTs and still-image metadata only."""
import argparse
import json
import re
from PIL import Image


def load_lut(profile):
    lut = profile.get('lut')
    if (profile.get('preview_only') is not True or profile.get('channels') != 'RGB'
            or profile.get('target') != 'sRGB transfer' or not isinstance(lut, list) or len(lut) != 3):
        raise ValueError('Expected lcd_calibration.py tone-preview.json')
    for row in lut:
        if (not isinstance(row, list) or len(row) != 256 or row[0] != 0 or row[-1] != 255
                or any(type(n) is not int for n in row) or row != sorted(row)):
            raise ValueError('Invalid LCD ramp')
    return sum(lut, [])


def temperature(line):
    m = re.search(r'\bTHERMAL_V1 zone=(\d{1,2}) mc=(-?\d{1,6})(?=\s|$)', line)
    if m:
        zone, mc = map(int, m.groups())
        if zone < 64 and -40000 <= mc <= 150000:
            return f'Z{zone} {mc/1000:.1f} C'
    if 'THERMAL_CP_V1 ' in line:
        readings = re.findall(r'\b(cmos|body|batt)_mc=(-?\d{1,6})(?=\s|$)', line)
        values = [f'{tag} {int(n)/1000:.1f} C' for tag,n in readings if -40000 < int(n) <= 150000]
        if values:
            return 'CP candidate: ' + ' / '.join(values)


class ThermalLog:
    def __init__(self, path):
        self.path = path
        self.offset = path.stat().st_size  # Ignore historical samples on startup.
        self.value = None
        self.sample = 0

    def read(self, now):
        try:
            size = self.path.stat().st_size
            if size < self.offset or size-self.offset > 65536:
                self.offset, self.value = size, None
            with self.path.open('rb') as stream:
                stream.seek(self.offset)
                for line in stream.read(65536).splitlines(keepends=True):
                    if not line.endswith(b'\n'):
                        break
                    self.offset += len(line)
                    text = line.decode(errors='replace')
                    if 'THERMAL_V1 ' in text or 'THERMAL_CP_V1 ' in text:
                        self.sample, self.value = now, temperature(text)
        except OSError:
            self.value = None
        return self.value if 0 <= now-self.sample < 10 else None


def flash_report(model, tag, software=None):
    fired = 'unknown'
    if model == 'ILME-FX30' and type(tag) is int and 0 <= tag <= 127 and not (tag & 32 and tag & 1):
        fired = 'yes' if tag & 1 else 'no'
    return dict(model=model, software=software, flash_tag=tag, fired_tag=fired,
                external_flash='unknown', ttl='unknown', preflash='unknown', full_frame_sync='unknown')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='Read EXIF, not physical flash confirmation')
    parser.add_argument('photo')
    with Image.open(parser.parse_args().photo) as image:
        exif = image.getexif()
        tag = exif.get_ifd(0x8769).get(0x9209, exif.get(0x9209))
        print(json.dumps(flash_report(exif.get(272), tag, exif.get(305)), indent=2))
