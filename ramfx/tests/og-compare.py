from pathlib import Path
import re,struct,sys
variants=[]
D=Path('ramfx/modules/camera/og-menu')
H=Path('reference/fx30-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check/helper')
for k,name in [('4','ogsq_fx30_v2'),('57','og57n_fx30_v1')]:
 h=(H/f'expected_sites_{name}.h').read_text()
 def arr(key): return [int(x,16) for x in re.findall(r'0x[\da-fA-F]+',re.search(r' '+key+r'\[.*?= (.*);',h)[1])]
 s=(D/f'og{k}-data.h').read_text(); it=iter(map(int,re.search(r'packed\d*\[\]=\{(.*?)\}',s)[1].split(',')));raw=bytearray()
 for b in it:
  if b==255 and (n:=next(it)):
   dist=next(it)+256*next(it)
   for _ in range(n):raw.append(raw[-dist])
  else:raw.append(b)
 p=0
 for i in range(9):
  a,n=struct.unpack_from('<IH',raw,p);p+=6
  assert raw[p:p+2*n]==bytes(arr(f'site{i}_old')+arr(f'site{i}_new'));p+=2*n
 offs=struct.unpack_from('<24H',raw,p);p+=48;assert offs==tuple(arr('rec_offs'))
 rows=[]
 dump=Path(sys.argv[1])
 report=(dump/'fx30_report.txt').read_text()
 for i in range(5):
  for v in [0,1]:
   j=48*i+24*v
   r=bytes(arr('rec_stock')[j:j+24]+arr('rec_new')[j:j+24])
   mode=struct.unpack_from('<I',raw,p)[0]
   assert mode==arr('rec_modes')[i] and len(r)==48
   if v: assert raw[p+4:p+52]==r
   else:
    addr=int(re.search(fr'stored_record_{mode:#x}\s+(0x\w+)',report)[1],16)
    page=(dump/f'cp_records_{addr&~4095:08x}.bin').read_bytes()
    live=bytes(page[(addr&4095)+o] for o in offs)
    assert live==r[:24] and live!=raw[p+4:p+28]
    print(k,hex(mode),'old mismatches:',sum(a!=b for a,b in zip(live,raw[p+4:p+28])),'NTSC: OK')
    rows.append('    {'+','.join(map(str,r))+'},')
  p+=52
 variants.append(rows)
assert variants[0]==variants[1]
text='/* FX30 6.01 L5/K5 rec_stock + rec_new, NTSC variant. See tests/og-compare.py. */\nstatic const u8 ntsc_records[5][48]={\n'+'\n'.join(rows)+'\n};\n'
out=D/'og-ntsc.h'
if '--generate' in sys.argv: out.write_text(text)
assert out.read_text()==text
