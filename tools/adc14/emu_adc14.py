#!/usr/bin/env python3
"""Run the built ADC14 helper libraries in Unicorn against a model camera. Offline; no camera.

Modelled on helper_fx30/emu_fx30_write.py's discipline, self-contained (the kit's
emu_built.py is not in this repository copy):

  - the coprocessor memory is the stock cpapp-b.bin image at VA 0x108000;
  - coprocessor transfers must be whole 64-byte lines to or from the allocated buffer;
  - a transfer TOWARDS the coprocessor may change only bytes of a listed site, and only
    to that site's stock or new bytes (per design) -- any other write fails the test;
  - /dev/mem, /proc files and the RAM-disk result file are modelled in Python.

Cases: probe on stock; force-a000 apply / apply-again / restore; force-a100 apply /
restore; both-forced then restore; every write refused on foreign guard bytes;
nothing written anywhere but the table line's site bytes, ever.

  python tools/adc14/emu_adc14.py
"""
import json
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]

import unicorn as U
from unicorn import arm64_const as R

BASE, CP_HI = 0x108000, 0x10000000
RAM_LO, RAM_HI = 0x400000000, 0x500000000
BUF_PHYS = 0x480000000                     # the fake DMA buffer's physical address (64-byte aligned, in RAM)
LIB_BASE = 0x40000000                      # where the helper .so is loaded
HOOK_BASE = 0x70000000                     # import stub page
STACK_TOP = 0x7F00000000
MAGIC_RET = 0x7FFFFF0000                   # constructor returns here: emulation end marker

CP_IMAGE = ROOT / "qemu" / "workspace" / "archive-2026-12" / "cpapp-b-stock.bin"

ENUM_LINE = 0x220DC0
E0, E1 = 0x220DC4, 0x220DC8
A000 = struct.pack("<I", 0xA000)
A100 = struct.pack("<I", 0xA100)

IMPORTS = ("_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer")

FAKE_FILES = {
    "/proc/version": b"Linux version 4.19.172 (fx30-model)\n",
    "/proc/cmdline": b"console=ttyS0 memrsv=0x00020000@0x41d000000:uc\n",
    "/proc/iomem": b"00000000-ffffffff : System RAM\n",
    "/proc/mounts": b"rootfs / rootfs rw 0 0\n",
    "/proc/modules": b"",
    "/proc/meminfo": b"MemTotal: 2000000 kB\n",
    "/proc/self/status": b"Name:\tim.elf\n",
    "/proc/self/maps": b"00400000-00500000 r-xp 00000000 00:00 0 /im.elf\n",
}

# allowed byte changes per design tag: cp address -> (stock byte, new byte)
def allowed_bytes(tag):
    al = {}
    if tag == "a000":
        for k in range(4):
            al[E1 + k] = (A100[k], A000[k])
    elif tag == "a100":
        for k in range(4):
            al[E0 + k] = (A000[k], A100[k])
    elif tag == "stock":
        for k in range(4):
            al[E0 + k] = (A100[k], A000[k])
            al[E1 + k] = (A000[k], A100[k])
    return al


def parse_elf(data):
    assert data[:4] == b"\x7fELF" and data[4] == 2
    e_phoff, e_phnum = struct.unpack_from("<Q", data, 0x20)[0], struct.unpack_from("<H", data, 0x38)[0]
    e_phentsize = struct.unpack_from("<H", data, 0x36)[0]
    ph = []
    for i in range(e_phnum):
        p_type, p_flags, p_off, p_va, _pa, p_filesz, p_memsz, p_align = struct.unpack_from("<IIQQQQQQ", data, e_phoff + i * e_phentsize)
        ph.append((p_type, p_flags, p_off, p_va, p_filesz, p_memsz))
    return ph


def dynamic_tags(mem_read, dyn_va, dyn_size):
    out = {}
    for off in range(0, dyn_size, 16):
        tag, val = struct.unpack_from("<qQ", mem_read(dyn_va + off, 16))
        if tag == 0:
            break
        out.setdefault(tag, []).append(val)
    return out


class Run:
    def __init__(self, libbytes, cpmem, allowed):
        self.uc = U.Uc(U.UC_ARCH_ARM64, U.UC_MODE_ARM)
        self.mem = cpmem                     # CP memory model: bytearray-backed dict of pages
        self.allowed = allowed
        self.bad = None
        self.result = bytearray()
        self.fds = {}
        self.next_fd = 3
        self.n_writes = 0
        self.maps = []                       # unicorn mapped (base, size) for /dev/mem identity maps
        self._load(libbytes)
        self.uc.hook_add(U.UC_HOOK_CODE, self.on_code, None, HOOK_BASE, HOOK_BASE + 0x100)
        self.uc.hook_add(U.UC_HOOK_INTR, self.on_intr)

    # ---------- CP memory model (page-granular, seeded from the stock image) ----------
    # ---------- ELF loading ----------
    def _load(self, data):
        uc = self.uc
        ph = parse_elf(data)
        lo = min(p[3] for p in ph if p[0] == 1)
        hi = max(p[3] + p[5] for p in ph if p[0] == 1)
        size = (hi - lo + 0xFFF) & ~0xFFF
        uc.mem_map(LIB_BASE + (lo & ~0xFFF), size + 0x1000)
        dyn = None
        for p_type, _fl, p_off, p_va, p_filesz, p_memsz in ph:
            if p_type == 1:
                uc.mem_write(LIB_BASE + p_va, data[p_off:p_off + p_filesz])
            elif p_type == 2:
                dyn = (p_va, p_memsz)
        assert dyn, "no PT_DYNAMIC"
        mem_read = lambda a, n: bytes(uc.mem_read(LIB_BASE + a, n))
        tags = dynamic_tags(mem_read, dyn[0], dyn[1])
        self.strtab = tags.get(5, [0])[0]
        self.symtab = tags.get(6, [0])[0]
        syment = tags.get(11, [24])[0]
        self.syment = syment
        # hook stubs: one per import, 0x10 apart
        uc.mem_map(HOOK_BASE, 0x1000)
        self.hook_for = {}
        for i, name in enumerate(IMPORTS):
            addr = HOOK_BASE + i * 0x10
            self.hook_for[addr] = name
            uc.mem_write(addr, b"\xc0\x03\x5f\xd6")  # ret (never executed: hooked first)
        # relocations: both .rela.dyn (DT_RELA) and .rela.plt (DT_JMPREL) — with -z now the
        # imports' GOT entries live in the PLT table and MUST be patched or the first call
        # jumps into unmapped memory
        tables = []
        if 7 in tags:
            tables.append((tags[7][0], tags.get(8, [0])[0]))
        if 23 in tags:
            tables.append((tags[23][0], tags.get(2, [0])[0]))
        applied, unknown = 0, {}
        for tbl, tblsz in tables:
            for off in range(0, tblsz, 24):
                r_off, r_info, r_addend = struct.unpack_from("<QQq", mem_read(tbl + off, 24))
                r_type = r_info & 0xFFFFFFFF
                r_sym = r_info >> 32
                loc = LIB_BASE + r_off
                if r_type == 1027:             # R_AARCH64_RELATIVE
                    uc.mem_write(loc, struct.pack("<Q", LIB_BASE + r_addend))
                    applied += 1
                elif r_type in (1025, 1026):   # GLOB_DAT / JUMP_SLOT
                    name = self.sym_name(mem_read, r_sym)
                    if name not in IMPORTS:
                        self.bad = f"unresolved import {name}"
                        continue
                    stub = next(a for a, n in self.hook_for.items() if n == name)
                    uc.mem_write(loc, struct.pack("<Q", stub))
                    applied += 1
                elif r_type == 0:
                    pass
                else:
                    unknown[r_type] = unknown.get(r_type, 0) + 1
        if unknown:
            print(f"  note: unhandled relocation types {unknown} (counted, not fatal if unused)")
        # init array
        self.ctors = []
        ia = tags.get(25, [0])[0]
        iasz = tags.get(27, [0])[0]
        for off in range(0, iasz, 8):
            self.ctors.append(struct.unpack("<Q", bytes(uc.mem_read(LIB_BASE + ia + off, 8)))[0])
        assert self.ctors, "no constructors"
        # stack + return marker
        uc.mem_map(STACK_TOP - 0x100000, 0x100000)
        uc.mem_map(MAGIC_RET & ~0xFFF, 0x1000)

    def sym_name(self, mem_read, index):
        off = self.symtab + index * self.syment
        st_name = struct.unpack_from("<I", mem_read(off, 4))[0]
        out = b""
        a = self.strtab + st_name
        while True:
            ch = mem_read(a, 1)
            if ch == b"\0" or not ch:
                break
            out += ch
            a += 1
        return out.decode()

    # ---------- unicorn memory helpers ----------
    def ensure_phys(self, base, size):
        for a, s in self.maps:
            if a <= base and base + size <= a + s:
                return
        b = base & ~0xFFF
        total = ((base + size - b) + 0xFFF) & ~0xFFF
        self.uc.mem_map(b, total)
        self.maps.append((b, total))

    # ---------- import hooks ----------
    def on_code(self, uc, address, size, _):
        name = self.hook_for.get(address)
        if not name:
            return
        x = lambda n: uc.reg_read(getattr(R, "UC_ARM64_REG_X%d" % n))
        ret = 0
        if name == "_Z9dmm_allocjPj":
            uc.mem_write(x(1), struct.pack("<I", 7))
            ret = BUF_PHYS
        elif name == "_Z8dmm_freej":
            ret = 0
        elif name == "sen_dma_transfer":
            d, src, dst, n = x(0) & 0xFFFFFFFF, x(1), x(2), x(3) & 0xFFFFFFFF
            ret = self.dma(d, src, dst, n)
        uc.reg_write(R.UC_ARM64_REG_X0, ret)
        uc.reg_write(R.UC_ARM64_REG_PC, uc.reg_read(R.UC_ARM64_REG_X30))

    def dma(self, d, src, dst, n):
        cp = src if d == 0 else dst
        buf = dst if d == 0 else src
        if d not in (0, 1) or buf != BUF_PHYS or cp & 63 or n & 63 or not 0 < n <= 4096 or cp < BASE or cp + n > CP_HI:
            self.bad = f"a transfer that is not whole lines to or from the buffer: dir {d} src {src:#x} dst {dst:#x} size {n}"
            self.uc.emu_stop()
            return 1
        if d == 0:
            self.uc.mem_write(buf, self.mem.read(cp, n))
        else:
            data = bytes(self.uc.mem_read(buf, n))
            now = self.mem.read(cp, n)
            for k in range(n):
                if data[k] != now[k]:
                    pair = self.allowed.get(cp + k)
                    if not pair or data[k] not in pair:
                        self.bad = f"a write that changes {cp + k:#x} to {data[k]:#x}, which is not a listed site's stock or new byte"
                        self.uc.emu_stop()
                        return 1
            self.n_writes += 1
            self.mem.write(cp, data)
        return 0

    # ---------- syscalls ----------
    def on_intr(self, uc, intno, *_):
        x = lambda n: uc.reg_read(getattr(R, "UC_ARM64_REG_X%d" % n))
        nr = uc.reg_read(R.UC_ARM64_REG_X8)
        ret = 0
        if nr == 56:                       # openat
            path = self.cstr(x(1))
            flags = x(2)
            ret = self.openat(path, flags)
        elif nr == 57:                     # close
            self.fds.pop(x(0), None)
        elif nr == 63:                     # read
            fd, buf, cnt = x(0), x(1), x(2)
            data = self.read_fd(fd, cnt)
            uc.mem_write(buf, data)
            ret = len(data)
        elif nr == 64:                     # write
            fd, buf, cnt = x(0), x(1), x(2)
            data = bytes(uc.mem_read(buf, cnt))
            if fd in self.fds and self.fds[fd][0] == "result":
                self.result += data
                ret = cnt
            else:
                ret = cnt                  # other files: discard
        elif nr == 222:                    # mmap
            addr, length, prot, flags, fd, off = x(0), x(1), x(2), x(3), x(4), x(5)
            ret = self.mmap(fd, length, off)
        elif nr == 215:                    # munmap
            ret = 0
        elif nr in (174, 175, 177):          # getuid/geteuid
            ret = 0
        else:
            print(f"  note: unhandled syscall {nr}; returning 0")
        uc.reg_write(R.UC_ARM64_REG_X0, ret & 0xFFFFFFFFFFFFFFFF)
        # note: when the UC_HOOK_INTR hook fires the PC already points at the instruction
        # AFTER the svc -- stepping further would skip the cmp that consumes the return value

    def cstr(self, a):
        out = b""
        while len(out) < 4096:
            ch = bytes(self.uc.mem_read(a + len(out), 1))
            if ch == b"\0":
                break
            out += ch
        return out.decode("utf8", "replace")

    def openat(self, path, flags):
        if path == "/tmp_wbshd/readcheck_result.txt":
            if flags & 0x40 and self.fds.get("result_exists"):
                return -17 & 0xFFFFFFFFFFFFFFFF // 2   # EEXIST as a small negative
            if flags & 0x40:
                if getattr(self, "result_created", False):
                    return (-17) & 0xFFFFFFFFFFFFFFFF
                self.result_created = True
                fd = self.next_fd
                self.next_fd += 1
                self.fds[fd] = ("result", None)
                return fd
        if path == "/dev/mem":
            fd = self.next_fd
            self.next_fd += 1
            self.fds[fd] = ("devmem", None)
            return fd
        if path in FAKE_FILES:
            fd = self.next_fd
            self.next_fd += 1
            self.fds[fd] = ("fake", FAKE_FILES[path], 0)
            return fd
        return (-2) & 0xFFFFFFFFFFFFFFFF     # ENOENT

    def read_fd(self, fd, cnt):
        ent = self.fds.get(fd)
        if not ent or ent[0] != "fake":
            return b""
        _, data, pos = ent
        out = data[pos:pos + cnt]
        self.fds[fd] = ("fake", data, pos + len(out))
        return out

    def mmap(self, fd, length, off):
        ent = self.fds.get(fd)
        if ent and ent[0] == "devmem":
            base = off & ~0xFFF
            total = ((off - base) + length + 0xFFF) & ~0xFFF
            self.ensure_phys(base, total)
            return base
        return (-1) & 0xFFFFFFFFFFFFFFFF

    # ---------- run ----------
    def go(self):
        self.uc.reg_write(R.UC_ARM64_REG_SP, STACK_TOP - 0x1000)
        self.uc.reg_write(R.UC_ARM64_REG_X30, MAGIC_RET)
        self.uc.emu_start(self.ctors[0], MAGIC_RET, count=200_000_000)
        if self.uc.reg_read(R.UC_ARM64_REG_PC) != MAGIC_RET and not self.bad:
            self.bad = "the constructor did not return"
        return self


class CpMem:
    """Coprocessor memory: the stock image at 0x108000, zeros elsewhere, page-backed."""

    def __init__(self, image):
        self.pages = {}
        self.image = image

    def page(self, a):
        a &= ~0xFFF
        if a not in self.pages:
            p = bytearray(4096)
            if BASE <= a < BASE + len(self.image):
                chunk = self.image[a - BASE:a - BASE + 4096]
                p[:len(chunk)] = chunk
            self.pages[a] = p
        return self.pages[a]

    def read(self, a, n):
        return bytes(self.page(a + k)[(a + k) & 0xFFF] for k in range(n))

    def write(self, a, data):
        for k, v in enumerate(data):
            self.page(a + k)[(a + k) & 0xFFF] = v

    def u32(self, a):
        return struct.unpack("<I", self.read(a, 4))[0]


def lib(tag):
    return (HERE / f"libJit_adc14_{tag}.so").read_bytes()


def outcome(run):
    text = bytes(run.result).decode("utf8", "replace")
    return text


def main():
    fails = []

    def check(cond, what):
        print(("PASS  " if cond else "FAIL  ") + what)
        if not cond:
            fails.append(what)

    image = CP_IMAGE.read_bytes()
    pins = json.loads((HERE / "pins.json").read_text()) if (HERE / "pins.json").is_file() else {}

    def fresh_mem():
        return CpMem(image)

    def run_lib(tag, mem):
        r = Run(lib(tag), mem, allowed_bytes(tag if tag != "check" else "none")).go()
        return r, outcome(r)

    # ---- 1. probe on a stock camera: verdict STOCK, zero writes
    mem = fresh_mem()
    r, text = run_lib("check", mem)
    check(not r.bad, f"probe: runs clean ({r.bad})")
    check("adc14 verdict: STOCK" in text, "probe: verdict STOCK on stock memory")
    check(r.n_writes == 0, "probe: zero write transfers, ever")

    # ---- 2. force-a000 on stock: DONE, entry1 changed, nothing else in memory
    mem = fresh_mem()
    before = mem.read(ENUM_LINE, 64)
    r, text = run_lib("a000", mem)
    check(not r.bad, f"force-a000: runs clean ({r.bad})")
    check("DONE: every site holds the target bytes" in text, "force-a000: result DONE")
    after = mem.read(ENUM_LINE, 64)
    diff = [i for i in range(64) if before[i] != after[i]]
    check(diff == [9], f"force-a000: exactly one byte differs in the table line (offset {diff})")
    check(mem.u32(E1) == 0xA000 and mem.u32(E0) == 0xA000, "force-a000: entry0/entry1 both 0xa000 after apply")

    # ---- 3. probe now: ADC14-FORCED
    r, text = run_lib("check", mem)
    check("adc14 verdict: ADC14-FORCED" in text, "probe after force-a000: verdict ADC14-FORCED")

    # ---- 4. apply again: NOTHING TO DO, memory unchanged
    snap = mem.read(ENUM_LINE, 64)
    r, text = run_lib("a000", mem)
    check("NOTHING TO DO" in text, "force-a000 again: NOTHING TO DO")
    check(mem.read(ENUM_LINE, 64) == snap and r.n_writes == 0, "force-a000 again: zero writes")

    # ---- 5. restore: DONE, memory byte-for-byte stock
    r, text = run_lib("stock", mem)
    check("DONE: every site holds the target bytes" in text, "restore after force-a000: DONE")
    check(mem.read(ENUM_LINE, 64) == before, "restore after force-a000: the line is byte-for-byte stock")

    # ---- 6. force-a100 path: apply, probe ADC12-FORCED, restore
    mem = fresh_mem()
    r, text = run_lib("a100", mem)
    check("DONE" in text and mem.u32(E0) == 0xA100, "force-a100: applied, entry0 0xa100")
    check(mem.u32(E1) == 0xA100, "force-a100: both entries 0xa100")
    r, text = run_lib("check", mem)
    check("adc14 verdict: ADC12-FORCED" in text, "probe after force-a100: verdict ADC12-FORCED")
    r, text = run_lib("stock", mem)
    check(mem.read(ENUM_LINE, 64) == before, "restore after force-a100: byte-for-byte stock")

    # ---- 7. both-forced state (a000 then a100 without restore): restore handles it
    mem = fresh_mem()
    run_lib("a000", mem)
    mem.write(E0, A100)                    # simulate the user forcing the other direction by hand
    r, text = run_lib("check", mem)
    check("adc14 verdict: BOTH-FORCED" in text, "both-forced state: probe says BOTH-FORCED")
    r, text = run_lib("stock", mem)
    check(mem.read(ENUM_LINE, 64) == before, "restore from both-forced: byte-for-byte stock")

    # ---- 8. foreign guard bytes: the force refuses, zero writes
    mem = fresh_mem()
    mem.write(E0 + 8 + 4, b"\xde\xad\xbe\xef")   # corrupt a virtual entry (inside a guard)
    r, text = run_lib("a000", mem)
    check(r.n_writes == 0, "foreign guard bytes: zero writes")
    check("not as expected" in text or "holds neither" in text or "could not be read" in text,
          "foreign guard bytes: refusal is in the result text")

    # ---- 9. restore on a stock camera: NOTHING TO DO
    mem = fresh_mem()
    r, text = run_lib("stock", mem)
    check("NOTHING TO DO" in text and r.n_writes == 0, "restore on stock: NOTHING TO DO, zero writes")

    # ---- 10. negative control: check the write-enforcement itself has teeth
    mem = fresh_mem()
    r = Run(lib("a000"), mem, {}).go()     # empty allow-list: ANY write must trip the model
    check(r.bad is not None and "not a listed site" in (r.bad or ""),
          "write-enforcement teeth: an empty allow-list stops the write")

    print()
    if fails:
        print(f"{len(fails)} FAILURES")
        return 1
    print("all emulation cases pass")
    return 0


if __name__ == "__main__":
    sys.exit(main())
