"""Archive the current RAMFX project without private runs, firmware or dumps."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
from hashlib import sha256
import subprocess, sys

root = Path(__file__).resolve().parents[2]
subprocess.run([sys.executable,root/'ramfx/tools/test-full-package.py'], check=True)
entries = {}
def add(path):
    rel=path.relative_to(root)
    if any(x in rel.parts for x in ('__pycache__','.git','pilot','camera_private')) or path.is_symlink():
        return
    if path.is_file():
        data=path.read_bytes()
        if path.suffix in ('.sh','.S'):
            data=data.replace(b'\r\n',b'\n')
        entries[rel.as_posix()] = data

for pattern in ('reference/fx30-open-gate-test/windows/tools/modding/designs/avdec8k_fx30_v1.json','reference/fx30-open-gate-test/windows/tools/reference/a7iv_602/0700_part_image/dev/nflasha15/share/pmbp/DeviceInfo.xml','fx30.py','requirements.txt','AGENTS.md','FX30-USB.cmd','tools/fx30*.py',
                'ramfx/*.md','ramfx/*.sh','ramfx/*.h','ramfx/evidence/ogplay-*',
                'ramfx/evidence/playback-601-*','ramfx/evidence/dev-plan-cl-og.md',
                'docs/qemu.md','docs/version-validation.md','qemu/kit/*',
                'reference/Sony-PMCA-RE/LICENSE.txt','reference/fx30-open-gate-test/LICENSE',
                'reference/fx30-open-gate-test/contrib/fx30_nrt_xml/*.py'):
    for f in root.glob(pattern): add(f)
for folder in ('ramfx/modules','ramfx/tools','qemu/kit/overlay','reference/Sony-PMCA-RE/pmca',
               'reference/fx30-open-gate-test/windows/tools/camera_tests/CT1_usb_first_contact',
               'reference/fx30-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check',
               'reference/fx30-open-gate-test/windows/tools/third_party/sony-pmca-re'):
    for f in (root/folder).rglob('*'):
        if f.suffix in ('.py','.sh','.S','.c','.inc','.h','.md','.json','.txt','.xml'): add(f)
for f in (root/'ramfx/real-camera-package-ogplay-still-601').rglob('*'): add(f)
entries['README.md']=entries['ramfx/OGPLAY-601.md']
entries['SHA256SUMS.txt']=''.join(f'{sha256(data).hexdigest()}  {name}\n' for name,data in sorted(entries.items())).encode()
out=root/'ramfx/RAMFX-601-OGPlay-project.zip'
with ZipFile(out,'w',ZIP_DEFLATED) as z:
    for name,data in sorted(entries.items()): z.writestr(name,data)
with ZipFile(out) as z:
    assert z.testzip() is None
    assert all(data==z.read(name) for name,data in entries.items())
print(out,len(entries),out.stat().st_size,sha256(out.read_bytes()).hexdigest())
