#!/usr/bin/env python3
"""Read FX30 QEMU getter backing words and validity bytes, without changing settings."""
import argparse, pathlib, re, time, uuid
parser=argparse.ArgumentParser()
parser.add_argument('run')
parser.add_argument('kind', choices=('state','imlog'))
args=parser.parse_args()
run=pathlib.Path(args.run).resolve(strict=True)
if not run.name.startswith('ramfx-'):
    raise SystemExit('not a RAMFX run')
qemu=[p for p in pathlib.Path('/proc').glob('*/cmdline') if p.is_file()]
def is_target(path):
    try:
        cmd=path.read_bytes().split(b'\0')
    except OSError:
        return False
    return bool(cmd and b'qemu-system-aarch64' in cmd[0] and
                any(str(run).encode()+b'/virt.dtb' in x for x in cmd[1:]))
if sum(is_target(p) for p in qemu) != 1:
    raise SystemExit('QEMU run identity mismatch')
token=uuid.uuid4().hex[:12]
parts=['echo BEGIN_'+token]
if args.kind=='state':
    parts+=['P=$(pidof im.elf)']
    for name,off,n in [('product','0x47d20b0',4),('drive','0x831ebd8',12),
        ('speed','0x8321714',16),('raw387','0x831da10',16),('drive_support','0x37a963c',4),
        ('drive_item1_show','0x4325db2',1),('speed_support','0x37e0cd4',4),
        ('raw387_support','0x37e0894',4)]:
        parts+=['echo FIELD_'+name, f'/simulation/menu-readmem /proc/$P/mem {off} {n} appFw.so 2>&1']
else:
    parts+=["grep -a FX30_RAMFX /tmp/im.log"]
parts+=['echo END_'+token]
cmd='; '.join(parts)
if len(cmd)>900: raise SystemExit('command too long')
q=pathlib.Path('/tmp/navq')
item=q/('%020d'%time.time_ns())
tmp=q.with_name('.fx30-ramfx-probe-'+token)
tmp.write_text('SHX:'+cmd.encode().hex(),encoding='ascii')
tmp.rename(item)
deadline=time.monotonic()+25
pattern=rb'(?m)^BEGIN_'+token.encode()+rb'\s*$([\s\S]*?)^END_'+token.encode()+rb'\s*$'
print('GUEST_COMMAND',cmd,flush=True)
while time.monotonic()<deadline:
    try:
        data=pathlib.Path('/tmp/sh-out.txt').read_bytes().replace(b'\r',b'')
        match=re.search(pattern,data)
        if match:
            lines=match[1].decode(errors='replace').splitlines()
            print('\n'.join(x for x in lines if x and not x.startswith('OBS ')))
            if args.kind=='state' and sum(x.startswith('FIELD_') for x in lines)!=8:
                raise SystemExit('incomplete state output')
            raise SystemExit(0)
    except FileNotFoundError:
        pass
    time.sleep(.15)
raise SystemExit('no matching SHX completion delimiters')
