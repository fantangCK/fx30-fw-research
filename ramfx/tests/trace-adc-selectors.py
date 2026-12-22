"""Offline FX30 6.01 selector comparison. No hardware, no patched instructions."""
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack_from
from itertools import product
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_PROT_READ, UC_PROT_EXEC
from unicorn.arm_const import (UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP, UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_R11, UC_ARM_REG_R4,
                              UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R8, UC_ARM_REG_R10)

BASE = 0x108000
CP = Path(__file__).resolve().parents[2] / 'qemu/workspace/archive-2026-12/cpapp-b-stock.bin'
CTX, SP = 0x3000000, 0x3100000


def main():
    image = CP.read_bytes()
    if sha256(image).hexdigest() != '2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247':
        raise ValueError('Expected stock FX30 6.01 CP')
    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    # Map selectors, request packer, asynchronous dispatch and driver. Enum table absent.
    for page in (0x457000, 0x4aa000, 0xa8a000, 0x352000, 0x8e9000, 0xd10000, 0x8e8000, 0x1038000, 0x1039000,
                 0x5c0000, 0xd12000, 0x458000, 0x43f000, 0xa7b000, 0xa6f000, 0x8e5000, 0x8e6000):
        cpu.mem_map(page, 4096, UC_PROT_READ | UC_PROT_EXEC)
        cpu.mem_write(page, image[page-BASE:page-BASE+4096])
    for page in (CTX, CTX+0x1000, CTX+0x5000, SP, 0x155d000, 0x15ce000, 0x1615000, 0x13bd000, 0x113c000):
        cpu.mem_map(page, 4096)
    cpu.reg_write(UC_ARM_REG_SP, SP)

    def word(addr, x):
        cpu.mem_write(addr, pack('<I', x))

    def run(begin, end, reg):
        cpu.emu_start(begin | 1, end, count=96)
        if cpu.reg_read(UC_ARM_REG_PC) != end:
            raise RuntimeError('Unexpected branch or instruction limit')
        return cpu.reg_read(reg)

    # Synthetic objects; execute the actual request consumer and both lookups.
    # Execute the stock virtual descriptor loader, stopping before hardware I/O.
    shadow = 0x1123000
    cpu.mem_map(shadow, 0x2000)
    rows = []
    for offset in range(0x1038d1c-BASE, 0x1039938-BASE, 20):
        addr, slow, fast = unpack_from('<I11xBB', image, offset)
        if not addr:
            break
        if not shadow <= addr < shadow+0x2000:
            raise ValueError('Unexpected descriptor destination')
        rows.append((addr, slow, fast))
    if len(rows) != 154 or len({r[0] for r in rows}) != 154:
        raise ValueError('Unexpected descriptor layout')
    print(f'{len(rows)} descriptor rows; {sum(x != y for _,x,y in rows)} different')
    expected_pages = {}
    for mode, col in ((0xa000,1),(0xa100,2)):
        page = bytearray(8192)
        for row in rows:
            page[row[0]-shadow] = row[col]
        expected_pages[mode] = page
    ctrl, descriptor = CTX+0x2000, CTX+0x3000
    cpu.mem_map(ctrl, 0x3000)
    word(0x13bd0d8, ctrl)
    word(ctrl, 0xd10c4c)
    word(ctrl+0x690, descriptor)
    word(ctrl+0x6f3, 1)
    word(descriptor+4, 31)
    word(descriptor+8, 0xd10d68)

    # RAM records are NOT present in the stock image. Use distinct sentinels
    # and synthetic zero filter state to identify provenance, not camera values.
    records = 0x20d93a4
    cpu.mem_map(0x20d9000, 0x3000)
    word(descriptor, 0xd12078)
    word(descriptor+0x10, records)
    for mode, index in ((0xa000, 25), (0xa100, 26)):
        for marker in (mode, mode ^ 0x100, 0x12345678):
            record = records + index * 0x160
            word(record+0x24, marker)
            word(CTX+0x694, mode)
            word(CTX+0x730, 0xffffffff)
            cpu.reg_write(UC_ARM_REG_SP, SP+0x800)
            cpu.reg_write(UC_ARM_REG_R11, CTX)
            cpu.reg_write(UC_ARM_REG_R10, CTX+0x69c)
            cpu.emu_start(0x4583c9, 0x4583f6, count=2000)
            if (cpu.reg_read(UC_ARM_REG_PC) != 0x4583f6 or
                    cpu.mem_read(CTX+0x730, 4) != pack('<I', marker) or
                    cpu.mem_read(CTX+0x70c, 0x160) != cpu.mem_read(record, 0x160)):
                raise AssertionError('GetParam copy mismatch')
            # Stop at the log call, not inside the logging implementation.
            for start, log, equal in ((0x458674, 0x45869a, 0x45869e),
                                      (0x4589fa, 0x458a10, 0x458a14)):
                cpu.reg_write(UC_ARM_REG_R0, CTX)
                cpu.reg_write(UC_ARM_REG_R4, CTX)
                run(start, equal if mode == marker else log, UC_ARM_REG_R0)
    print('GetParam: 6 synthetic record copies and 12 comparisons passed')

    # Run stock calculator outputs through GetParam and the consumer copy.
    # These records omit later runtime adjustments observed on the camera.
    from runpy import run_path
    stock = run_path(str(Path(__file__).with_name('stock-adc-params.py')))['calculate']()
    cpu.mem_map(0x45a000, 4096, UC_PROT_READ | UC_PROT_EXEC)
    cpu.mem_write(0x45a000, image[0x45a000-BASE:0x45b000-BASE])
    for mode in (0xa000, 0xa100):
        index, data, _ = stock[mode]
        cpu.mem_write(records+index*0x160, data)
        word(CTX+0x694, mode)
        cpu.reg_write(UC_ARM_REG_SP, SP+0x800)
        cpu.reg_write(UC_ARM_REG_R11, CTX)
        cpu.reg_write(UC_ARM_REG_R10, CTX+0x69c)
        cpu.emu_start(0x4583c9, 0x4583f6, count=2000)
        if cpu.reg_read(UC_ARM_REG_PC)!=0x4583f6 or cpu.mem_read(CTX+0x730,4)!=pack('<I',mode):
            raise AssertionError('Stock parameter copy failed')
        cpu.reg_write(UC_ARM_REG_R10, CTX)
        word(SP+0x84c, 0xffffffff)
        run(0x45a4b2, 0x45a4ba, UC_ARM_REG_R0)
        if cpu.mem_read(SP+0x84c,1) != data[0x12:0x13]:
            raise AssertionError('Consumer byte mismatch')
        print(f'{mode:04X} calculated +12h -> context +71Eh -> stack +4Ch: {data[0x12]}')

    def submit(mode):
        # Separate call sites: assume the same object and no intervening change.
        if cpu.mem_read(CTX+0x694, 4) != pack('<I', mode):
            raise AssertionError('Unexpected mode in caller context')
        previous = cpu.mem_read(0x13bd0f0, 4)
        word(ctrl+0x534, 0xffffffff)
        word(ctrl+0x540, 0xffffffff)
        cpu.reg_write(UC_ARM_REG_SP, SP+0x800)
        cpu.reg_write(UC_ARM_REG_R4, CTX)
        word(SP+0x818, 0xffffffff)
        # Poison all target bytes to detect skipped writes, including zeros.
        target = expected_pages[mode]
        poison = target.copy()
        for addr, _, _ in rows:
            poison[addr-shadow] ^= 255
        cpu.mem_write(shadow, bytes(poison))
        cpu.emu_start(0x43f849, 0x352c78, count=2100)
        if cpu.reg_read(UC_ARM_REG_PC) != 0x352c78:
            raise RuntimeError('Driver rejected request or left expected block')
        if (cpu.mem_read(SP+0x818, 4) != pack('<I', mode) or
                cpu.mem_read(0x13bd0ec, 8) != previous + pack('<I', mode) or
                cpu.mem_read(ctrl+0x548, 1) != bytes([1])):
            raise AssertionError('Packer, async history or dispatch flag mismatch')
        if cpu.mem_read(shadow, 8192) != target:
            raise AssertionError(f'Descriptor mismatch for {mode:04X}')
        actual = int.from_bytes(cpu.mem_read(ctrl+0x534, 4), 'little')
        index = cpu.mem_read(ctrl+0x540, 1)[0]
        if (actual, index) != (mode, {0xa000: 25, 0xa100: 26}[mode]):
            raise AssertionError((mode, actual, index))
        # Continue past shadow loading with synthetic ctrl+24 == 0.
        # Poison the destination so a stale mode cannot satisfy the assertion.
        if cpu.mem_read(ctrl+0x24, 1) != b'\0':
            raise AssertionError('Unexpected control state')
        word(ctrl+0x10, 0xffffffff)
        old = cpu.mem_read(ctrl+0x538, 4)
        target_fn = run(0x352c78, 0x352cc4, UC_ARM_REG_R2)
        # Re-establish the earlier stop boundary for the next replay.
        cpu.ctl_remove_cache(0x352c78, 0x352cc6)
        if (target_fn != 0x354101 or cpu.reg_read(UC_ARM_REG_R0) != ctrl or
                cpu.mem_read(ctrl+0xc, 8) != old + pack('<I', mode)):
            raise AssertionError('Post-shadow mode handoff mismatch')
        cpu.reg_write(UC_ARM_REG_SP, SP)
        return index

    # Check the entry fast return separately, never on a connected camera.
    for value in (0, 0xa000, 0xa100, 0x1234):
        cpu.mem_write(0x155d6a6, pack('<H', value))
        cpu.reg_write(UC_ARM_REG_SP, SP+0x800)
        cpu.reg_write(UC_ARM_REG_LR, 0x457001)
        cpu.reg_write(UC_ARM_REG_R0, CTX)
        result = run(0x4571ec, 0x457000 if value else 0x457214, UC_ARM_REG_R0)
        if value and result != value:
            raise AssertionError('Unexpected init return')
        print(f'entry {value:04X}: ' + (f'return {result:04X}' if value else 'normal path'))
    for mode in (0xa100, 0xa000, 0xa100):
        cpu.mem_write(0x155d6a6, pack('<H', mode))
        word(CTX+0x694, 0xffffffff)
        cpu.reg_write(UC_ARM_REG_SP, SP+0x800)
        cpu.reg_write(UC_ARM_REG_R11, CTX)
        run(0x4582b4, 0x4582c0, UC_ARM_REG_R0)
        print(f'caller +694 -> async -> shadow: {mode:04X} index={submit(mode)}')
    cpu.mem_write(0x155d6a6, bytes(2))
    cpu.reg_write(UC_ARM_REG_SP, SP)
    # V7 envelope: the caller-specific inputs are NOT present in the photos.
    # Feed the early return into the other fragment as a counterexample only.
    word(0x155d3c0, 1)
    cpu.mem_write(0x15ce4f2, b'\x01')
    for kind, code, special, expected in ((0,0,0,0xa000), (1,1,0,0xa100), (0,0,1,0xa100)):
        cpu.mem_write(0x155d6a6, pack('<H', 0xa000))
        cpu.reg_write(UC_ARM_REG_SP, SP+0x800)
        cpu.reg_write(UC_ARM_REG_LR, 0x457001)
        cpu.reg_write(UC_ARM_REG_R0, CTX)
        first = run(0x4571ec, 0x457000, UC_ARM_REG_R0)
        cpu.reg_write(UC_ARM_REG_SP, SP)
        word(CTX+0xf0, kind)
        word(CTX+0xf4, 0)
        word(CTX+0x134, code)
        cpu.reg_write(UC_ARM_REG_R10, CTX)
        cpu.reg_write(UC_ARM_REG_R4, special)
        cpu.reg_write(UC_ARM_REG_R6, first)
        out = run(0x4aaa72, 0x4aaaea, UC_ARM_REG_R6)
        if (first, out) != (0xa000, expected):
            raise AssertionError((kind, code, special, first, out))
        print(f'Synthetic early return {first:04X} -> second {out:04X}: {kind=} {code=} {special=}')
    cpu.mem_write(0x155d6a6, bytes(2))
    total = fast = 0
    for flag, kind, aux, code, special, extra in product(range(2), range(8), range(2), range(29), range(2), range(2)):
        word(0x155d3c0, flag)
        word(0x15ce4f2, extra)
        for off, val in ((0x3c, kind), (0x38, aux), (0x210, code), (0x1614, special),
                         (0xf0, kind), (0xf4, aux), (0x134, code)):
            word(CTX+off, val)
        cpu.reg_write(UC_ARM_REG_R4, CTX)
        cpu.reg_write(UC_ARM_REG_R8, CTX+0x5aec)
        cpu.reg_write(UC_ARM_REG_R6, 0)
        init = run(0x45728a, 0x457330, UC_ARM_REG_R5)
        cpu.reg_write(UC_ARM_REG_R10, CTX)
        cpu.reg_write(UC_ARM_REG_R4, special)
        cpu.reg_write(UC_ARM_REG_R6, 0xa000)
        second = run(0x4aaa72, 0x4aaaea, UC_ARM_REG_R6)
        eligible = kind in (1,4) or (kind & 2 and not aux)
        selected = code in (1,2,5,8,19,24,25,26,27)
        expected = 0xa100 if flag and ((special and extra) or (eligible and selected)) else 0xa000
        if init != expected or second != expected:
            raise AssertionError((flag,kind,aux,code,special,extra,init,second,expected))
        # Synthetic selector comparison, not a replay of the capture scheduler.
        word(CTX+0x694, init)
        index = submit(init)
        if (flag, kind, aux, code, special, extra) in ((1,1,0,1,0,0), (1,1,0,0,0,0)):
            print(f'offline code={code}: Init={init:04X} SyncCandidate={second:04X} DriveIndex={index}')
        total += 1
        fast += second == 0xa100
    print(f'{total} matched cases; A000={total-fast}, A100={fast}; synthetic inputs, not capture frequencies')


if __name__ == '__main__':
    main()
