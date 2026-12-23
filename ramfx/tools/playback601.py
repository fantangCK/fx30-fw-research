"""Offline FX30 6.01 playback decisions. Requires Unicorn 2 and local evidence."""
from pathlib import Path
from hashlib import sha256
import runpy
import re
import struct
from unicorn import UC_HOOK_CODE, Uc, UC_ARCH_ARM64, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_X0 as X, UC_ARM64_REG_LR as LR, UC_ARM64_REG_SP as SP, UC_ARM64_REG_PC as PC

base = Path(__file__).resolve().parents[1]
menu = base / "modules/menu"
lab = base / "evidence/local/record-setup/a6700-playback-601"
av = (lab / "av.bin").read_bytes()
lm = (lab / "lm.bin").read_bytes()
assert sha256(av).hexdigest() == "35a17d2db0131a1c2a83f29a11722b69924ea70eae801ff69d343cecddded8a3"
assert sha256(lm).hexdigest() == "2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce"


def profile(name):
    source = (menu / name).read_text()
    start, end = map(int, re.search(r"LM\d*=(\d+), END\d*=(\d+)", source).groups())
    stream = iter(map(int, re.search(r"\[\]=\{([\d,]+)\}", source)[1].rstrip(",").split(",")))
    raw = bytearray()
    for b in stream:
        if b == 255 and (n := next(stream)):
            dist = next(stream) + 256 * next(stream)
            assert 0 < dist <= len(raw)
            for _ in range(n):
                raw.append(raw[-dist])
        else:
            raw.append(b)
    assert len(raw) == end
    blob = bytearray(lm)
    while start < end:
        off, n, change = struct.unpack_from("<IBB", raw, start)
        start += 6
        assert blob[off:off+n] == raw[start:start+n], hex(off)
        start += n
        if change:
            blob[off:off+n] = raw[start:start+n]
            start += n
    assert start == end
    return bytes(blob)


def playback():
    blob = bytearray(av)
    count = 0
    for line in (menu / "pb-data.h").read_text().splitlines():
        if not line.startswith("static const struct pb_site pb_sites_"):
            continue
        for addr, before, after in re.findall(r"\{(0x\w+),\{([^}]+)\},\{([^}]+)\}", line):
            a = int(addr, 16)
            old, new = [bytes(int(x, 16) for x in seq.split(",")) for seq in (before, after)]
            assert blob[a:a+4] == old
            blob[a:a+4] = new
            count += 1
    assert count == 19
    return bytes(blob)


def machine(blob):
    cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    cpu.mem_map(0, 0x1000000)
    cpu.mem_write(0, blob)
    for addr in (0x115e54, 0x23e200, 0xf00000):
        cpu.hook_add(UC_HOOK_CODE, lambda c,*_: c.emu_stop(), begin=addr, end=addr)
    return cpu


def run(cpu, start, stop, args):
    for i in range(29):
        cpu.reg_write(X+i, args.get(i, 0))
    cpu.reg_write(LR, 0xf00000)
    cpu.reg_write(SP, 0xe00000)
    cpu.emu_start(start, stop, count=128)
    assert cpu.reg_read(PC) in (stop, 0xf00000, 0x115e54, 0x23e200)


libs = [machine(b) for b in (lm, profile("og4-data.h"), profile("og57-data.h"))]
cams = [machine(b) for b in (av, playback())]
print("dimensions | libmpr stock/OG4/OG57 | format stock/PB | aspect stock/PB")
for w, h in [(3840,2160), (3840,2560), (4096,2160), (5760,3840), (5760,2160), (5760,3839), (7680,4320)]:
    classes, formats, aspects = [], [], []
    for cpu in libs:
        matches = []
        for i in range(8):
            run(cpu, 0x17fe70, 0xf00000, {1:w | h<<16, 2:i})
            if cpu.reg_read(X):
                matches.append(i)
        classes.append(matches)
    for cpu in cams:
        run(cpu, 0x115d68, 0x115dc8, {4:w, 27:w, 24:h})
        formats.append(None if cpu.reg_read(PC) == 0x115dc8 else cpu.reg_read(X+8))
        run(cpu, 0x23e0c0, 0x23e1b8 if cpu is cams[0] else 0x23e200, {1:w, 2:h})
        aspects.append(None if cpu.reg_read(PC) == 0x23e1b8 else cpu.reg_read(X))
    print(w, h, classes, formats, aspects)

    if (w, h) == (3840, 2160):
        assert classes == [[2]] * 3 and formats == [23, 23] and aspects == [2, 2]
    if (w, h) == (3840, 2560):
        assert classes == [[], [2], [2]] and formats == [None, 23] and aspects == [None, 2]
    if w == 5760:
        assert classes == [[], [], [2]] and formats == [None, 23] and aspects == [None, 2]
    validators = []
    for cpu in libs:
        addr = 0xc00000
        cpu.mem_write(addr, bytes(0x300))
        cpu.mem_write(addr+12, struct.pack("<HH", w, h))
        cpu.mem_write(addr+256, struct.pack("<I", 0xdead))
        run(cpu, 0x222268, 0xf00000, {1:addr, 2:addr+256, 3:addr+512})
        validators.append((int.from_bytes(cpu.mem_read(addr+256,4),"little"), cpu.mem_read(addr+512,1)[0]))
    print("validator", validators)
    valid, unset = (1, 0), (0xdead, 0)
    if (w,h) == (3840,2560):
        assert validators == [unset, valid, unset]
    if w == 5760:
        assert validators == [unset, unset, valid if h == 3840 else unset]
    # Offline candidate: dispatch the existing decision paths only for exact
    # OG rasters. Do not change any input dimensions or the installed module.
    slot = {(3840,2560): 1, (5760,3840): 2}.get((w,h), 0)
    selected = (classes[slot], validators[slot], formats[bool(slot)], aspects[bool(slot)])
    if slot:
        assert selected == ([2], valid, 23, 2)
    else:
        assert selected == (classes[0], validators[0], formats[0], aspects[0])

ref = runpy.run_path(str(base.parent / "reference/fx30-open-gate-test/contrib/fx30_nrt_xml/verify_fx30_nrt_xml.py"))
for name in ("og4-data.h", "og57-data.h"):
    blob = profile(name)
    for w, h in [(3840,2160), (1920,1080)]:
        meta = ref["run_nrt_meta_wrapper_init_emu"](blob, width=w, height=h, aspect_enum=1)
        assert meta["ret"] == 0 and meta["set_device_called"]
        xml = ref["run_real_set_video_layout_emu"](blob, meta["video_layout_raw_struct"])
        print(name, w, h, xml["attrs"])

        if w == 3840:
            expected = ("3840","2560") if name == "og4-data.h" else ("5760","3840")
            assert (xml["attrs"]["pixel"], xml["attrs"]["numOfVerticalLine"]) == expected

for cpu, expected in zip(cams, [(0x47d,0x47f), (0x47c,0x47e)]):
    for start, stop, reg, arg in [(0x217168,0x21718c,20,expected[0]),
                                   (0x2171e4,0x217208,21,expected[1])]:
        run(cpu, start, stop, {19:0xc00000})
        assert cpu.reg_read(X+2) == cpu.reg_read(X+reg) == arg
print("PASS classification and channel arguments only. No allocation or decoding.")
# Execute one fixed set of four AArch64 dispatchers for the whole matrix.
# The 0xd00000 text is scratch RAM in Unicorn only.
import subprocess
import sys
cmd = ["bash", "playback601-lab.sh"]
if sys.platform == "win32":
    cmd = ["wsl", "-d", "Ubuntu", "--", *cmd]
text = subprocess.check_output(cmd, cwd=base / "tools")
assert 0x180 < len(text) < 0x200


def lab(blob, sites):
    cpu = machine(blob)
    cpu.mem_write(0xd00000, text)
    for address, offset in sites:
        delta = 0xd00000 + offset - address
        cpu.mem_write(address, struct.pack("<I", 0x14000000 | (delta >> 2)))
    return cpu


def decisions(lib, cam, w, h):
    classes = []
    for i in range(8):
        run(lib, 0x17fe70, 0xf00000, {1:w | h<<16, 2:i})
        if lib.reg_read(X):
            classes.append(i)
    addr = 0xc00000
    lib.mem_write(addr, bytes(0x300))
    lib.mem_write(addr+12, struct.pack("<HH", w, h))
    lib.mem_write(addr+256, struct.pack("<I", 0xdead))
    run(lib, 0x222268, 0xf00000, {1:addr, 2:addr+256, 3:addr+512})
    value = int.from_bytes(lib.mem_read(addr+256,4), "little")
    flag = lib.mem_read(addr+512,1)[0]
    run(cam, 0x115d68, 0x115dc8, {4:w, 27:w, 24:h})
    fmt = None if cam.reg_read(PC) == 0x115dc8 else cam.reg_read(X+8)
    run(cam, 0x23e0c0, 0x23e1b8, {1:w, 2:h})
    aspect = None if cam.reg_read(PC) == 0x23e1b8 else cam.reg_read(X)
    return classes, value, flag, fmt, aspect


combined = lab(lm, [(0x17feb8, 0), (0x22235c, 0x80)])
camera = lab(av, [(0x115d68, 0x100), (0x23e0f0, 0x180)])
tested = 0
for width in (1280,1920,3839,3840,3841,4096,5759,5760,5761,7680):
    for height in (720,1080,2159,2160,2161,2559,2560,2561,3839,3840,3841,4320):
        actual = decisions(combined, camera, width, height)
        expected = decisions(libs[0], cams[0], width, height)
        if (width,height) in ((3840,2560),(5760,3840)):
            expected = ([2],1,0,23,2)
        assert actual == expected, (width,height,actual,expected)
        tested += 1
print("PASS AArch64 shared playback dispatch", tested, "rasters (Unicorn only)")

# Actual compact in-place av-cam rows, no synthetic executable area.
compact = bytearray(av)
words = re.findall(r'\{(0x\w+),(0x\w+)\}', (menu/'pb-exact.h').read_text())
assert words
for off, value in words:
    struct.pack_into('<I',compact,int(off,16),int(value,16))
exact = machine(bytes(compact))
def av_result(cpu,w,h):
    run(cpu,0x115d44,0x115dc8,{4:w,24:h})
    fmt = None if cpu.reg_read(PC)==0x115dc8 else cpu.reg_read(X+8)
    run(cpu,0x23e0c0,0x23e1b8,{1:w,2:h})
    aspect = None if cpu.reg_read(PC)==0x23e1b8 else cpu.reg_read(X)
    return fmt,aspect

n = 0
for w in (0,320,640,800,1280,1440,1920,2048,3839,3840,3841,4096,5759,5760,5761,7680,8192,65535):
    for h in (0,480,720,1080,2159,2160,2161,2559,2560,2561,3839,3840,3841,4320,65535):
        expected = (23,2) if (w,h) in ((3840,2560),(5760,3840)) else av_result(cams[0],w,h)
        got = av_result(exact,w,h)
        assert got == expected, (w,h,got,expected)
        n += 1
print('PASS real in-place av-cam rows',len(words),'words',n,'rasters')

# Trace the real caller too: the return value alone cannot prove display geometry.
import json
design = json.loads((base.parent/'reference/fx30-open-gate-test/windows/tools/modding/designs/avdec8k_fx30_v1.json').read_text())
for row in design['code_sites'] + design['data_sites']:
    if 'new' not in row:
        continue
    off = int(row['file_off'],16)
    before, after = bytes.fromhex(row['old']), bytes.fromhex(row['new'])
    assert compact[off:off+len(before)] == before
    compact[off:off+len(before)] = after


def descriptor(blob, width, height):
    cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    cpu.mem_map(0,0x1000000)
    cpu.mem_write(0,bytes(blob))
    src,dst = 0xd00000,0xd10000
    cpu.mem_write(src+0x1c,struct.pack('<II',width,height))
    run(cpu,0x23bd24,0x23bd58,{20:src,25:dst})
    assert cpu.reg_read(PC)==0x23bd58
    return (*struct.unpack('<HH',cpu.mem_read(dst+0x32,4)),cpu.mem_read(dst+0x26,1)[0])


def decoder_rows(blob, wh=(3840,2560)):
    cpu = machine(bytes(blob))
    src, obj = 0xd00000,0xc00000
    cpu.mem_write(src+0x48,struct.pack('<HH',*wh))
    # +0x10 is an input to the caller, *not* the generated type at +0x54.
    for clip in (10,11,12,13,17,23):
        cpu.mem_write(src+0x10,struct.pack('<I',clip))
        run(cpu,0x2174ac,0x217508,{19:obj,20:src})
        slot = cpu.reg_read(X+23)
        # Resume after the external setup call. No allocator or hardware model.
        run(cpu,0x21750c,0x217584,{19:obj,20:src,23:slot})
        yield clip,slot,cpu.reg_read(X+27),cpu.reg_read(X+21)


for wh in [(3840,2160),(3840,2560),(5760,3840),(4096,2160)]:
    desc=descriptor(compact,*wh)
    assert desc==(*wh,5 if wh[0]==4096 else 2)
    print('descriptor width/height/aspect', desc)
for stock,active in zip(decoder_rows(av),decoder_rows(compact)):
    assert stock[1:]==(int(stock[0]==17),4096,2160)
    assert active[1:]==((1,4096,2160) if stock[0]==17 else (0,7690,4320))
    print('input10/slot/width/height', stock, '->', active)

# Use the actual two libmpr profiles and compact av-cam code, not the
# combined scratch dispatcher. The validator is distinct from the preview.
for wh, slot in (((3840, 2560), 1), ((5760, 3840), 2)):
    for candidate in (1, 2):
        classes, value, flag, _, _ = decisions(libs[candidate], cams[0], *wh)
        if candidate == slot:
            assert (classes, value, flag) == ([2], 1, 0)
        else:
            assert value == 0xdead
    assert av_result(exact, *wh) == (23, 2)
    assert list(decoder_rows(compact, wh)) == list(decoder_rows(compact))
    print("PASS matched validator and format", wh, "profile", slot)

# Follow the actual type selection before the create-channel call.
# The caller stores w22 at sp+0xf4, descriptor base sp+0xa0. The original
# +0x10 survives the copy. No association between a frame rate and a field
# value is assumed. We stop before setup and do not simulate its result.
caller_cpu = machine(bytes(compact))
src = 0xd00000
for kind, field, flag, expected in [(15, 17, 1, 11), (0, 17, 0, 12),
                                    (0, 17, 1, 13), (0, 23, 1, 10),
                                    (15, 23, 0, 11)]:
    caller_cpu.mem_write(src, bytes(0x70))
    caller_cpu.mem_write(src+12, struct.pack("<II", kind, field))
    run(caller_cpu, 0x2286a8, 0x2286f4, {21:src, 20:flag})
    generated = caller_cpu.reg_read(X+22)
    assert generated == expected
    for wh in ((3840,2560), (5760,3840)):
        caller_cpu.mem_write(src+0x48, struct.pack("<HH", *wh))
        caller_cpu.mem_write(src+0x54, struct.pack("<I", generated))
        run(caller_cpu, 0x2174ac, 0x217508, {19:0xc00000, 20:src})
        slot = caller_cpu.reg_read(X+23)
        assert slot == int(field == 17)
    print("input0c/input10/flag -> generated54/slot", kind, field, flag, generated, slot)

