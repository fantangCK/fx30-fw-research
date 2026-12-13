#!/usr/bin/env python3
"""QEMU-only visibility test: flip FX30 model column of native Drive item1.
Does not alter support, inhibition, code, or camera settings. Use off to restore.
"""
import argparse, pathlib, re, time, uuid
p=argparse.ArgumentParser()
p.add_argument('run',type=pathlib.Path)
p.add_argument('action',choices=('read','on','off'))
a=p.parse_args()
run=a.run.resolve(strict=True)
def qemu_target(path):
    try: args=path.read_bytes().split(b'\0')
    except OSError: return False
    return args[0].endswith(b'/qemu-system-aarch64') and any(b'file='+str(run).encode()+b'/virt.dtb,addr=0x400002000' in arg for arg in args[1:])
if not run.name.startswith('ramfx-native-') or sum(qemu_target(x) for x in pathlib.Path('/proc').glob('*/cmdline'))!=1:
    raise SystemExit('refusing: not exactly one matching native-menu QEMU')
def shell(body):
    token=uuid.uuid4().hex[:12]
    cmd=f'echo BEGIN_{token}; {body}; echo END_{token}'
    if len(cmd)>900: raise ValueError('guest line too long')
    print('GUEST_COMMAND',cmd,flush=True)
    q=pathlib.Path('/tmp/navq')
    stage=q.with_name('.fx30-drive-visible-'+token)
    stage.write_text('SHX:'+cmd.encode().hex(),encoding='ascii')
    stage.rename(q/('%020d'%time.time_ns()))
    pat=re.compile(rb'(?m)^BEGIN_'+token.encode()+rb'\s*$([\s\S]*?)^END_'+token.encode()+rb'\s*$')
    end=time.monotonic()+28
    while time.monotonic()<end:
        try:
            m=pat.search(pathlib.Path('/tmp/sh-out.txt').read_bytes().replace(b'\r',b''))
            if m:
                out='\n'.join(x for x in m[1].decode(errors='replace').splitlines() if x and not x.startswith('OBS '))
                print(out,flush=True)
                return out
        except FileNotFoundError: pass
        time.sleep(.15)
    raise TimeoutError('no matching guest acknowledgement; use read before retry')
def inspect():
    out=shell('P=$(pidof im.elf); /simulation/menu-readmem /proc/$P/mem 0x47d20b0 4 appFw.so; /simulation/menu-readmem /proc/$P/mem 0x4325db2 1 appFw.so')
    product=re.search(r'(?m)^([a-f0-9]+): 07 00 00 00\s*$',out)
    row=re.search(r'(?m)^([a-f0-9]+): (00|01)\s*$',out)
    pid=re.findall(r'READMEM /proc/(\d+)/mem',out)
    if not product or not row or len(pid)!=2 or len(set(pid))!=1 or int(product[1],16)-0x47d20b0!=int(row[1],16)-0x4325db2:
        raise RuntimeError('unexpected menu row, product, PID, or appFw base')
    return pid[0],int(row[1],16),int(row[2],16)
pid,addr,old=inspect()
if a.action=='read':
    print(f'pid={pid} addr={addr:#x} value={old}')
    raise SystemExit(0)
new=int(a.action=='on')
if old==new:
    raise SystemExit('refusing: pre-image not in expected state')
rd=f'/simulation/menu-readmem /proc/{pid}/mem 0x4325db2 1 appFw.so'
out=shell(f"if test $(pidof im.elf) = {pid} && {rd} | grep -q ': {old:02x}$'; then (exec 8<>/proc/{pid}/mem && printf '\\00{new}' | dd bs=1 count=1 seek={addr} >&8); echo DD_RC:$?; else echo PREIMAGE_FAILED; fi")
after=inspect()
if after!=(pid,addr,new):
    raise SystemExit(f'failed verification: after={after}; inspect before any retry')
print(f'pid={pid} addr={addr:#x} before={old} after={new} dd_reported_success={"DD_RC:0" in out}')
if 'DD_RC:0' not in out: raise SystemExit('write achieved but guest did not report success: restore with off if on')
