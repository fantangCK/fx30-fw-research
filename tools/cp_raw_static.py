"""Read-only FX30 CP 6.01 inspection. Addresses on the CLI are hexadecimal VAs."""
import hashlib
import re
import struct
import sys
from pathlib import Path

from capstone import CS_ARCH_ARM, CS_MODE_THUMB, Cs

BASE = 0x108000
SHA = "2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247"


def dump(data, start, length, code=True):
    if start < BASE or length < 1 or start - BASE + length > len(data):
        raise ValueError("Range outside image")
    block = data[start - BASE:start - BASE + length]
    if code:
        md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
        md.skipdata = True
        for va, _, op, args in md.disasm_lite(block, start):
            print(f"{va:08x}/{va-BASE:08x} {op} {args}")
    else:
        for i in range(0, length, 16):
            print(f"{start+i:08x}/{start+i-BASE:08x}", block[i:i+16].hex(" ", 2))


def modes(data):
    def read(va, fmt="I"):
        return struct.unpack_from("<" + fmt, data, va - BASE)

    # Reconstruct the input records to 0x354bd8, not the contents of live RAM.
    print("idx mode col CS+12 fmtIdx bits code H H*bits tail cmd1 cmd19:1a timing+4")
    for i in range(31):
        mode, = read(0xd10d68 + 4*i)
        col, = read(0x1039938 + 4*i)
        cs, = read(0xd11050 + 28*i + 10, "B")
        fmt, = read(0xd113b4 + 12*i + 4)
        bits, = read(0x354c54 + 4*fmt)
        code, = read(0x354c74 + 4*fmt)
        width = sum(read(0xe0278a + 38*i, "9H"))
        tail = (width * bits & 0x7e) or 0x80
        cmd1, = read(0x1038d20 + col, "B")
        lo, = read(0x1038de8 + col, "B")
        hi, = read(0x1038dfc + col, "B")
        timing, = read(0xe03270 + 14*i + 4, "H")
        print(i, f"{mode:04x}", col, cs, fmt, bits, code, width, width*bits,
              hex(tail), hex(cmd1), lo + 256*hi, timing)
    for va in (0x42e3bc, 0x4aabe4):
        print(f"ConvertRawOutBit {va:08x}/{va-BASE:08x}", read(va, "8I"))
    for enc, delta in enumerate(read(0x24e9c4, "17B")):
        dest = 0x24e9c4 + 2 * delta
        print(f"CalcMemSize enc={enc} -> {dest:08x}/{dest-BASE:08x}")


def scan(data):
    modes(data)
    for v in (6192, 4128, 6240, 6656, 9288, 10836, 12384, 9420, 10990,
              9288*4128, 10836*4128, 12384*4128):
        literal = [m.start() for m in re.finditer(re.escape(struct.pack("<I", v)), data)]
        print(v, "u32 (non-overlapping)", len(literal), "aligned", sum(i % 4 == 0 for i in literal))
        if len(literal) <= 32:
            print(" ".join(f"{o+BASE:08x}/{o:08x}" for o in literal))
    # Thumb MOVW T3: imm4:i:imm3:imm8. Candidate hits can also be data.
    for m in re.finditer(rb"(?=([@-O][\xf2\xf6].[\x00-\x7f]))", data, re.S):
        o = m.start()
        if o & 1:
            continue
        a, b, c, d = m[1]
        v = (a & 15) << 12 | (b & 4) << 9 | (d >> 4) << 8 | c
        if v in (6192, 4128, 6240, 6656, 9288, 10836, 12384):
            dump(data, BASE + o, 4)
    changed = 0
    for i in range(154):
        o = 0xf30d1c + 20 * i
        p, = struct.unpack_from("<I", data, o)
        cmd, = struct.unpack_from("<H", data, p - BASE - 2)
        if data[o+15] != data[o+16]:
            changed += 1
            print(f"{o+BASE:08x}/{o:08x} cmd={cmd:04x} p={p:08x}", data[o+4:o+20].hex(" "))
    print("changed rows:", changed)


if __name__ == "__main__":
    image = Path(sys.argv[1]).read_bytes()
    if len(image) != 17220776 or hashlib.sha256(image).hexdigest() != SHA:
        raise SystemExit("Unexpected CP image")
    if len(sys.argv) == 2:
        scan(image)
    for spec in sys.argv[2:]:
        addr, size = spec.lstrip("@").split(":")
        dump(image, int(addr, 16), int(size, 16), not spec.startswith("@"))
