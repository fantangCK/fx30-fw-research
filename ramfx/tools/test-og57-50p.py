"""FX30 6.01 offline descriptor selection only. Never exports an image."""
from pathlib import Path
import json
import hashlib
import struct
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_X0 as X, UC_ARM64_REG_PC as PC

root = Path(__file__).resolve().parents[2]
design = json.loads((root / "reference/fx30-open-gate-test/windows/tools/modding/designs/ogfile57r300m1_fx30_v4.json").read_bytes())
av = (root / "ramfx/evidence/local/record-setup/a6700-playback-601/av.bin").read_bytes()
assert hashlib.sha256(av).hexdigest() == design["artifact_sha256"]["av-cam.bin"]
table, stride = 0x392758, 0x90
uhd, og = (3840, 2160), (5760, 3840)


def match(cpu, index, size):
    # Start after the logging prologue. Ordinary input, no special mode.
    data = bytearray(0x90)
    desc = table + stride * index
    for src, dst in [(0,24),(4,28),(12,32),(8,36),(16,56),(20,120),(24,124)]:
        data[dst:dst+4] = av[desc+src:desc+src+4]
    struct.pack_into("<HH", data, 8, *size)
    cpu.mem_write(0xe00000, bytes(data))
    cpu.reg_write(X+19, 0xe00000)
    cpu.reg_write(X+20, 3)
    cpu.emu_start(0x224578, 0x2246e0, count=100000)
    assert cpu.reg_read(PC) == 0x2246e0
    return cpu.reg_read(X)


def experiment():
    cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    cpu.mem_map(0, 0x1000000)
    cpu.mem_write(0, av)
    rows = []
    for i in range(689):
        off = table + i*stride
        if (struct.unpack_from("<3I",av,off)==(4,0,1)
                and struct.unpack_from("<HH",av,off+126)==uhd):
            rows.append(i)
    assert rows and all(match(cpu,i,uhd)==i for i in rows)
    for p in design["patches"]:
        if p["binary"] != "av-cam.bin":
            continue
        off = int(p["file_off"],16)
        old = bytes.fromhex(p["old"])
        assert av[off:off+len(old)] == old
        cpu.mem_write(off,bytes.fromhex(p["new"]))
    assert match(cpu,40,og)==40
    assert all(match(cpu,i,og)==0xffffffff for i in rows)
    # Test ONLY the raster field. Do not infer core, memory or timing support.
    for i in rows:
        cpu.mem_write(table+i*stride+126,struct.pack("<HH",*og))
    for i in rows:
        assert match(cpu,i,og)==i and match(cpu,i,uhd)==0xffffffff
        print("50p matched",i,"profile",struct.unpack_from("<I",av,table+i*stride+40)[0])
    # Second pass: model the three 25p descriptor fields only. The
    # associated 50p profile, allocator and sensor timing are NOT validated.
    template = table + 40*stride
    for i in rows:
        dest = table+i*stride
        for rel, length in ((0x38,8),(0x78,10),(0x85,1)):
            source = template+rel
            assert av[source:source+length] == av[dest+rel:dest+rel+length]
            cpu.mem_write(dest+rel, bytes(cpu.mem_read(source,length)))
        assert match(cpu,i,og)==i and cpu.mem_read(dest+0x78,1)==bytes([2])
        assert cpu.mem_read(dest+0x28,4)==av[dest+0x28:dest+0x2c]
    assert match(cpu,40,og)==40
    # Each descriptor references a separate AVC profile. Locate it by key,
    # verify all raster copies, and model the 25p geometry without copying
    # cadence, bitrate, or pretending to know the required 50p level.
    seen=set()
    for i in rows:
        key=av[table+i*stride+40:table+i*stride+44]
        offsets=[o for o in range(0x3ac000,0x3cf000-256,4)
                 if av[o+32:o+36]==key and av[o+4:o+8]==struct.pack("<HH",*uhd)]
        assert len(offsets)==1
        off,=offsets
        assert off not in seen
        seen.add(off)
        original=av[off:off+256]
        assert bytes(cpu.mem_read(off,256))==original
        assert original[0x9b]==3 and struct.unpack_from("<HH",original,0x9c)==(24,48)
        for rel,fmt in ((4,"<HH"),(0x34,"<II"),(0x8e,"<HH")):
            assert struct.unpack_from(fmt,original,rel)==uhd
            cpu.mem_write(off+rel,struct.pack(fmt,*og))
        assert original[76:88]==av[0x3ad1e8+76:0x3ad1e8+88]
        cpu.mem_write(off+76,bytes(cpu.mem_read(0x3ad1e8+76,12)))
        cpu.mem_write(off+0x9b,bytes([1]))
        changed=bytes(cpu.mem_read(off,256))
        assert changed[0x9c:]==original[0x9c:]
        assert changed[32:36]==key and changed[0x9b]==cpu.mem_read(table+i*stride+133,1)[0]==1
        assert struct.unpack_from("<HH",changed,4)==struct.unpack_from("<II",changed,0x34)==struct.unpack_from("<HH",changed,0x8e)==og
        assert match(cpu,i,og)==i
    print("PASS",len(seen),"profile geometry and M=1. Level, timing and memory still unresolved.")
    print("25p control OK. No encoder, sensor or allocation emulated.")


if __name__ == "__main__":
    experiment()
