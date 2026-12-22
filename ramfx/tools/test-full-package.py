"""Verify the integrated package from its service parts without touching USB."""
from pathlib import Path
import re
import struct
import sys

base = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(base/'tools'))
import fx30_chunked as transport

package = transport.load_package(base/'ramfx/real-camera-package-ogplay-still-601')
module = b''.join(part.data for part in package.parts)
assert module == package.module and len(package.parts)==2
assert package.module_sha256 == 'c96418aced2f444fb779e57619609a85bb1728fc14a0ebf06603646cd8f75876'
assert package.trigger_sha256 == '29a2aba8205032c6c85b189c83710614ccb511b3bad0340cbe3df5bca210ad39'
for label in ('RAW: Lossless','RAW: Compressed','RAW: Uncompressed','Burst: Hi+',
              'Drive: Single','FL2-FL3 Lmat','Fujifilm Lmat','Leica Lmat','TEST: R/B Swap',
              'OG Playback','AVDEC8K: Off','AVDEC8K: On (test)','OG geometry (test)',
              'Video Settings','Recording Setup','4K OG','5.7K OG 25p','Quality',
              '1080 OS 50p','1080 OS 59.94p','Status: 4K OG%s','Status: %s %s%s%s',
              'RAMFX R7 OG57 Test','Switch to Still first','OG ready: switch to Movie','geometry rollback','PUBLISHED'):
    assert label.encode() in module, label
for old in (b'OGoff',b'OSoff',b'4K OG 50p'):
    assert old not in module, old
rows = re.findall(r'\{(0x\w+),(0x\w+)\}', (base/'ramfx/modules/menu/playback/pb-exact.h').read_text())
assert len(rows)==62
assert b''.join(struct.pack('<II',int(a,16),int(b,16)) for a,b in rows) in module
transport.selftest(package)
print('PASS module, bound trigger, both parts, menu strings, geometry table, transport')

