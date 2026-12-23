"""FX30 6.01 offline only: bounded differential replay of the 0x88fd96 call."""
from hashlib import sha256
from itertools import product
from pathlib import Path
from struct import pack
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn import arm_const as arm

IMAGE = Path(__file__).resolve().parents[2] / 'qemu/workspace/archive-2026-12/cpapp-b-stock.bin'
CTX = 0x3000000
RET = CTX + 0x8000


def replay(image, field, kind, table, debug):
    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    cpu.mem_map(0x100000, 0x2500000)
    cpu.mem_write(0x108000, image)
    cpu.mem_map(CTX, 0x10000)
    cpu.mem_write(CTX+0x14, pack('<H', kind))
    cpu.mem_write(CTX+0x40, bytes([field]))
    cpu.mem_write(CTX+0x80, pack('<I', CTX+0x2000))
    if table:
        cpu.mem_write(CTX+0x2008, pack('<I', CTX+0x3000))
        cpu.mem_write(CTX+0x3004, pack('<HHII', 0x9416, 0, 0, 0x1000))
    if debug:
        cpu.mem_write(0x1398e38, bytes([30]))
    for reg, value in ((arm.UC_ARM_REG_R0, CTX), (arm.UC_ARM_REG_R1, CTX+0x1000),
                       (arm.UC_ARM_REG_SP, CTX+0xf000), (arm.UC_ARM_REG_LR, RET | 1)):
        cpu.reg_write(reg, value)
    reads, writes = set(), []

    def observe(c, access, addr, size, value, _):
        reads.update(range(addr-CTX, addr-CTX+size))

    def record(c, access, addr, size, value, _):
        writes.append((c.reg_read(arm.UC_ARM_REG_PC), addr, size, value))

    cpu.hook_add(UC_HOOK_MEM_READ, observe, begin=CTX-16, end=CTX+0x90)
    cpu.hook_add(UC_HOOK_MEM_WRITE, record)
    cpu.emu_start(0x88fd97, RET, count=20000)
    if cpu.reg_read(arm.UC_ARM_REG_PC) != RET or 0x14 not in reads or not writes:
        raise AssertionError('Incomplete execution or inactive observer')
    return reads, writes, cpu.reg_read(arm.UC_ARM_REG_R0)


def main():
    image = IMAGE.read_bytes()
    if sha256(image).hexdigest() != '2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247':
        raise ValueError('Expected stock FX30 6.01 CP')
    seen = set()
    for case in product(range(6), range(2), range(2)):
        a, b = (replay(image, field, *case) for field in (12, 14))
        if a != b or 0x40 in a[0]:
            raise AssertionError(('New consumer evidence', case, a[0], b[0]))
        seen.update(a[0])
    if 0x42 not in seen:
        raise AssertionError('Adjacent-field control missing')
    print('24 synthetic pairs: +14h and +42h observed; +40h not read; identical writes and R0')
    print('Coverage limited to tested 88fd96 paths; not a sensor or RAW replay.')


if __name__ == '__main__':
    main()
