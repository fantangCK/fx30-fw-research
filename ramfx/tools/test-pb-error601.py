"""Execute the FX30 6.01 error callbacks offline, stubbing external calls."""
from pathlib import Path
from hashlib import sha256
import struct
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X0 as X, UC_ARM64_REG_LR as LR, UC_ARM64_REG_PC as PC, UC_ARM64_REG_SP as SP

lm = (Path(__file__).resolve().parents[1]/"evidence/local/record-setup/a6700-playback-601/lm.bin").read_bytes()
assert sha256(lm).hexdigest()=="2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce"
cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
cpu.mem_map(0,0x800000)
cpu.mem_write(0,lm)
state_ptr = 0x400000
cpu.mem_write(0x2faf30,struct.pack("<Q",state_ptr))
cpu.mem_write(0x2f9a08,struct.pack("<Q",state_ptr+256))
cpu.mem_write(state_ptr+256+144,struct.pack("<Q",0x500000))
calls = []


def external(c,pc,size,user):
    if pc==0xfc8bc:
        msg=c.mem_read(c.reg_read(X),c.reg_read(X+1))
        calls.append(("event",*struct.unpack_from("<HH",msg)))
    elif pc==0xfc168:
        calls.append(("notify",c.reg_read(X),c.reg_read(X+1)))
    else:
        calls.append("prepare-stop" if pc==0x82850 else "play-stop")
    c.reg_write(X,0)
    c.reg_write(PC,c.reg_read(LR))


for fn in (0xfc8bc,0xfc168,0x82850,0x7d390):
    cpu.hook_add(UC_HOOK_CODE,external,begin=fn,end=fn)


def run(entry,state):
    calls.clear()
    cpu.mem_write(state_ptr,struct.pack("<I",state))
    cpu.reg_write(SP,0x700000)
    cpu.reg_write(LR,0x600000)
    cpu.emu_start(entry,0x600000,count=160)
    assert cpu.reg_read(PC)==0x600000 and cpu.reg_read(SP)==0x700000
    return list(calls)


for state in range(7):
    decode=run(0xfcc80,state)
    error=run(0xfeb10,state)
    assert decode==[("event",0x2313,0x160),("notify",0x500000,2),("event",0x2313,0x16f)]
    path=["prepare-stop"] if state==1 else ["play-stop"] if 2<=state<=5 else []
    assert error==[("event",0x2313,0x4a0),*path,("event",0x2313,0x4af)]
    print("PASS state",state,path)

# Exercise the notifier itself, with only locking, logging and the final
# consumer stubbed. Confirm the event value and callback arguments.
notify_cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
notify_cpu.mem_map(0,0x800000)
notify_cpu.mem_write(0,lm)
observed=[]
def stub(c,pc,size,user):
    if pc==0xfeb10:
        observed.append((c.reg_read(X),c.reg_read(X+1)))
    c.reg_write(X,0)
    c.reg_write(PC,c.reg_read(LR))
for fn in (0x7dfa0,0x80ef0,0xfbe5c,0xfeb10):
    notify_cpu.hook_add(UC_HOOK_CODE,stub,begin=fn,end=fn)
for active in (0,1):
    observed.clear()
    notify_cpu.mem_write(state_ptr,struct.pack("<4IQ",active,37,0,0,0xfeb10))
    notify_cpu.reg_write(SP,0x700000)
    notify_cpu.reg_write(LR,0x600000)
    notify_cpu.reg_write(X,state_ptr)
    notify_cpu.reg_write(X+1,2)
    notify_cpu.emu_start(0xfc168,0x600000,count=160)
    assert notify_cpu.reg_read(PC)==0x600000
    assert struct.unpack("<I",notify_cpu.mem_read(state_ptr+8,4))[0]==2*active
    assert observed==([(37,2)] if active else [])
print("PASS notification storage and callback arguments")
