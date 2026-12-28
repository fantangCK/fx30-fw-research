"""Offline ILME-FX30 6.01 audit. Run with Python 3.11+ and host cc on Linux."""
import collections, csv, hashlib, json, struct, subprocess, sys, tempfile, tomllib
from pathlib import Path

KIT = Path(sys.argv[1])
OUT = Path(sys.argv[2])
SRC = Path(__file__).resolve().parent
OG = SRC.parent/'modules/videomodel'
REV = '709800d5e496ee4fc88fd8f028a53bf0a6723410'

def read(path):
    return subprocess.check_output(['git','-C',KIT,'show',REV+':catalogue/'+path])

def decode(module, family, count, offset):
    def block(key, start):
        data = bytearray()
        for op in module['ops']:
            if op.get('alloc') == key and isinstance(op.get('new'),str):
                if key=='code' and not data:
                    assert op['addr']=='0x0' and len(op['new'])==16
                else:
                    assert int(op['addr'],16) == start+len(data)
                data.extend(bytes.fromhex(op['new']))
        return data
    data = block('data',4096)
    code = block('code',16)
    spans = list(struct.iter_unpack('<IHBB',data[:8*count]))
    size = sum(r[1] for r in spans)
    old = data[8*count:8*count+size]
    new = old.copy()
    zero, off, end = struct.unpack_from('<3I',code,offset)
    assert zero == off == 0 and end in (3069,4668)
    pos = (8*count+size+7)&~7
    stream = data[pos:pos+end]
    i = at = 0
    def number():
        nonlocal i
        value = 0
        for shift in range(0,32,7):
            x = stream[i]; i += 1
            value |= (x&127)<<shift
            if x<128:
                return value
        raise ValueError('varint')
    while i<end:
        at += number()
        n = number()
        assert n and at+n<=size and i+n<=end
        new[at:at+n] = stream[i:i+n]
        i += n; at += n
    result = {}
    p = 0
    for idx,(a,n,k,level) in enumerate(spans):
        if k==1:
            k=family['mode']
        elif 4<=k<16:
            k=family['more'][k-4]
        for j in range(n):
            assert (k,a+j) not in result
            result[k,a+j] = (old[p],new[p],(19,16,5)[level],idx)
            p+=1
    return result

def compare(exe, region, kit):
    pilot = {}
    for line in subprocess.check_output([exe,region],text=True).splitlines():
        owner,*fields = line.split()
        k,a,x,y,z = map(int,fields)
        assert (k,a) not in pilot
        pilot[k,a] = (x,y,z,owner)
    stats = collections.Counter()
    with (OUT/(region+'.csv')).open('w',newline='') as f:
        w=csv.writer(f)
        w.writerow('area_or_record offset kit_stock kit_4k level span pilot_stock default order owner default_result order_result'.split())
        for key in sorted(kit.keys()|pilot.keys()):
            x,y,l,s=kit.get(key,('',)*4)
            a,b,c,o=pilot.get(key,('',)*4)
            if x==y and a==b==c:
                continue
            def classify(v):
                if x=='': return 'pilot-only'
                if a=='': return 'kit-only'
                if x!=a: return 'stock-conflict'
                return 'same' if y==v else 'different'
            w.writerow([*map(hex,key),x,y,l,s,a,b,c,o,classify(b),classify(c)])
            stats[hex(key[0]),classify(b),classify(c)] += 1
    print(region,sorted(stats.items()))
    for table in (kit,pilot):
        for col in range(2 if table is kit else 3):
            print(struct.unpack('<4I',bytes(table[2,0x3926e8+j][col] for j in range(16))))

if not __debug__: raise RuntimeError('requires assertions')
OUT.mkdir(parents=True,exist_ok=True)
raw=read('cameras/ILME-FX30/6.01/open-gate-menu.json')
assert hashlib.sha1(b'blob %d\0'%len(raw)+raw).hexdigest()=='39ef6bf17099d6d8f92320f9981e69777231318c'
paths=['bodies/ILME-FX30-6.01.toml','ogmenu.py','steps.py','menu.c']
files={p:read('features/open-gate-menu/src/'+p) for p in paths}
families=tomllib.loads(files[paths[0]].decode())['families']
files['catalogue']=raw
for path in [OG/x for x in ['fx30_vm_tables.h','og4_order.h','pilot_videomodel.c','recording.inc','native_profile.inc','hs_profile.inc','gen_fx30_vm_tables.py']]+list((OG.parent/'playback').glob('pb_*.h')):
    files[path.name]=path.read_bytes()
(OUT/'inputs.json').write_text(json.dumps(dict(rev=REV,families=families,sha256={p:hashlib.sha256(b).hexdigest() for p,b in files.items()}),indent=2))
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'inventory'
    subprocess.run(['cc','-I',OG,SRC/'og4_inventory.c','-o',exe],check=True)
    for m in json.loads(raw)['inputs']['modules']:
        r,n,o={'ogmenu_fx30_v6':('ntsc',616,0x3150),'ogmenu_pal_fx30_v6':('pal',704,0x3154)}[m['name']]
        compare(exe,r,decode(m,families[r],n,o))
