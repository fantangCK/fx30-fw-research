"""Offline regression for selected FX30 6.01 still-photo CP instructions.

Requires Unicorn 2 and a local stock cpapp-b.bin. No camera access, no OS,
MMIO, queue, scheduler, image or file writer. Fixtures stand in for those.
"""
import argparse
import hashlib
from pathlib import Path
from struct import pack, unpack

from unicorn import (Uc, UC_ARCH_ARM, UC_ARCH_ARM64, UC_MODE_ARM, UC_MODE_THUMB,
                     UC_PROT_EXEC, UC_PROT_READ, UC_PROT_WRITE)
from unicorn.arm64_const import (UC_ARM64_REG_PC, UC_ARM64_REG_X19, UC_ARM64_REG_X20,
                                 UC_ARM64_REG_X21, UC_ARM64_REG_X24, UC_ARM64_REG_X25, UC_ARM64_REG_X26)
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R10, UC_ARM_REG_SP)

STOCK = '2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247'
BASE = 0x108000
# Synthetic objects, never camera addresses.
C, W, PARAM, STATE, TABLE, SP, END = (0x2000000, 0x2008000, 0x2009000, 0x200a000,
                                     0x200a100, 0x200f000, 0x2010000)
SEQ = 0x12345678
REGS = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)


def check(actual, expected):
    if actual != expected:
        raise ValueError(f'CP replay: got {actual!r}, expected {expected!r}')


def check_group(ap, seal, prepared, review):
    """Feed the CP packet to the stock AP normal counter, without any MPR call."""
    from photo_ap_static import STOCK as AP_STOCK
    check(hashlib.sha256(ap).hexdigest(), AP_STOCK)
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    for page in (0x2db8000, 0x2dbd000, 0x2dc2000, 0x2dc3000, 0x2e2c000, 0x2e2e000):
        u.mem_map(page, 4096, UC_PROT_READ | UC_PROT_EXEC)
        u.mem_write(page, ap[page:page+4096])
    state, group, packet, payload = 0x100000, 0x100580, 0x100600, 0x100700
    u.mem_map(state, 4096, UC_PROT_READ | UC_PROT_WRITE)
    u.mem_write(state+0x4b0, pack('<Q', group))
    # Keep the review queue head separate from the still group and the
    # 1007 payload. Run the stock 1005 unpacker and review assignment only.
    head, info = state+0x800, state+0x900
    u.mem_write(state+0x500, pack('<Q', head))
    u.mem_write(packet, review)
    u.reg_write(UC_ARM64_REG_X19, packet)
    u.reg_write(UC_ARM64_REG_X20, info)
    u.emu_start(0x2e2cf80, 0x2e2cf88, count=2)
    check(u.reg_read(UC_ARM64_REG_PC), 0x2e2cf88)
    u.reg_write(UC_ARM64_REG_X21, state)
    u.reg_write(UC_ARM64_REG_X26, info)
    u.emu_start(0x2db8bcc, 0x2db8bf0, count=9)
    check(u.reg_read(UC_ARM64_REG_PC), 0x2db8bf0)
    last = unpack('<Q', u.mem_read(head, 8))[0]
    check(last, 39)
    u.mem_write(packet, seal)
    u.reg_write(UC_ARM64_REG_X19, packet)
    u.reg_write(UC_ARM64_REG_X20, payload)
    u.emu_start(0x2e2ea00, 0x2e2ea08, count=2)  # 1007 +c -> 64-bit target
    check(u.reg_read(UC_ARM64_REG_PC), 0x2e2ea08)
    total = unpack('<Q', u.mem_read(payload, 8))[0]
    # Original target vs a synthetic selected group. Changing the latter
    # alone does not close review. No message is sent to a camera.
    for entries, target, index in ((prepared, total, last), (total, total, last),
                                   (prepared, prepared, last), (prepared, prepared, prepared-1)):
        u.mem_write(payload, pack('<Q', target))
        u.mem_write(group, pack('<QQq', 0, 0, -1))
        u.reg_write(UC_ARM64_REG_X19, group)
        for _ in range(entries):
            u.emu_start(0x2dbd598, 0x2dbd5b4, count=7)  # one cap_data_entry_proc_normal
            check(u.reg_read(UC_ARM64_REG_PC), 0x2dbd5b4)
        u.reg_write(UC_ARM64_REG_X20, state)
        u.reg_write(UC_ARM64_REG_X24, payload)
        u.reg_write(UC_ARM64_REG_X25, group)
        # Nonempty ordinary group, no prior count. Execute through b.ne.
        u.emu_start(0x2dc2df8, 0x2dc2e1c, count=9)
        check(unpack('<QQ', u.mem_read(group+8, 16)), (entries, target))
        check(u.reg_read(UC_ARM64_REG_PC), 0x2dc2e1c if entries == target else 0x2dc2e6c)
        # Test pop eligibility separately, without executing GroupingEnd.
        u.emu_start(0x2dc2e6c, 0x2dc2e78, count=3)
        check(u.reg_read(UC_ARM64_REG_PC), 0x2dc2e78 if entries == target else 0x2dc2edc)
        u.mem_write(head, pack('<Qq', index, -1))
        u.reg_write(UC_ARM64_REG_X26, head)
        u.emu_start(0x2dc2f34, 0x2dc2f48, count=5)
        check(unpack('<QQ', u.mem_read(head, 16)), (index, target))
        u.reg_write(UC_ARM64_REG_X19, head)
        u.emu_start(0x2dc2f70, 0x2dc2f80, count=4)
        check(u.reg_read(UC_ARM64_REG_PC), 0x2dc2f80 if index+1 == target else 0x2dc366c)
        print(f'AP normal group: {entries}/{target}, pop eligible: {entries == target}, '
              f'review index {index}, equality: {index+1 == target}')


def replay(image, ap=None):
    check(hashlib.sha256(image).hexdigest(), STOCK)
    u = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    # Only map the pages containing the routines and their inline switch tables.
    for page in (0x40b000, 0x428000, 0x429000, 0x433000, 0x435000, 0x436000,
                 0x441000, 0x446000, 0x44d000, 0x459000, 0xa37000, 0xa38000, 0xa63000,
                 0xa6b000, 0xa6d000, 0xa6e000):
        u.mem_map(page, 4096, UC_PROT_READ | UC_PROT_EXEC)
        u.mem_write(page, image[page-BASE:page-BASE+4096])
    for addr, size in ((0x12bc000, 8192), (0x1547000, 4096), (0x155d000, 4096),
                       (0x155a000, 4096), (C, END-C)):
        u.mem_map(addr, size, UC_PROT_READ | UC_PROT_WRITE)

    def put(addr, value):
        u.mem_write(addr, pack('<I', value))

    def word(addr):
        return unpack('<I', u.mem_read(addr, 4))[0]

    def segment(start, stop):
        u.emu_start(start | 1, stop, count=1000)
        check(u.reg_read(UC_ARM_REG_PC), stop)
        return u.reg_read(UC_ARM_REG_R0)

    def call(start, *args, stop=END):
        u.reg_write(UC_ARM_REG_LR, END | 1)
        u.reg_write(UC_ARM_REG_SP, SP)
        for i, reg in enumerate(REGS):
            u.reg_write(reg, args[i] if i < len(args) else 0)
        return segment(start, stop)

    # S1-ready re-arbitration. Stop the positive control BEFORE notifying 3026.
    put(STATE+4, TABLE)
    put(TABLE+4, 0x40b451)
    check(call(0xa3863e, STATE), 0)
    check(word(STATE+0x10), 0)
    put(TABLE+0x14+16, 1)  # fixture: normal S2 candidate already present
    check(call(0xa37534, TABLE), 1)
    check(call(0xa3863e, STATE, stop=0xa386ca), 1)
    print('S1 recheck: no candidate -> return 0; candidate 1 -> 3026 boundary (not a grant)')

    # The two inputs share one source selector. Exercise every two-source
    # combination; do not run the notification or capture-start routines.
    priority = [0, 6, 6, 10, 3, 2, 1, 7, 8, 11, 5, 4, 9]
    check([call(0x40b450, i) for i in range(13)], priority)
    put(TABLE+0x14+16, 0)
    for i in range(1, 13):
        put(TABLE+0x14+16*i, 1)
        for j in range(i+1, 13):
            put(TABLE+0x14+16*j, 1)
            check(call(0xa37534, TABLE), i if priority[i] >= priority[j] else j)
            put(TABLE+0x14+16*j, 0)
        put(TABLE+0x14+16*i, 0)
    gate = STATE+0x40
    put(STATE+8, gate)
    for s1 in (0, 1, 10):
        put(gate+4, s1)
        for s2 in range(1, 13):
            allowed = s2 == 7 if not s1 else (s2 == 4) == (s1 == 10)
            check(call(0x40b3bc, gate, s2), int(allowed))
    # Even a compatible pair does not override a live release lock.
    put(gate+4, 1)
    u.reg_write(UC_ARM_REG_R4, 2)
    u.reg_write(UC_ARM_REG_R5, STATE)
    for locks, stop in ((1, 0xa38758), (0, 0xa386fe)):
        put(gate+8, locks)
        segment(0xa386e6, stop)
    print('CP: 66 source pairs select one winner; S1 combination and release lock checked separately')

    # Independent fixture: a normal capture has already been granted. Supply
    # only mode and sequence; exposure/continuous numbers come from stock code.
    put(PARAM+0x134, 1)
    put(0x12bc9d8, SEQ)
    put(0x1547838, SEQ)
    put(W, C)
    put(0x12bc9d8+0xdf0, 0xfffffff0)  # synthetic S2 request tick near 32-bit wrap
    call(0xa63752, PARAM)
    check((word(0x1547868), word(0x154783c), word(0x1547848)), (1, 3, 0))
    check(call(0xa63e2a, 1), 0)
    for i in range(40):
        u.mem_write(C, bytes(0x7000))
        call(0x428604, C, stop=0x428786)
        check((word(C+0x5ae0), word(C+0x208), word(C+0x20c), word(C+0x210)), (SEQ, i, i, 1))
        # Skip the separate acquisition request; continue with the stock
        # classifier which also fills C+5f60 for the after-read selector.
        segment(0x4287b2, 0x428816)
        check(word(C+0x5f60), 1)
        check(call(0x436980, C), 3)
        # Vary the selector inputs independently. Stop before tracing.
        put(C+0x7fc, i % 2)
        put(C+0xb64, 4 if i & 2 else 0)
        call(0x435d54, PARAM, W, stop=0x435ee0)
        check(u.reg_read(UC_ARM_REG_R2), 15 + i % 2)
        call(0x433aa0, PARAM, W, stop=0x433b4c)
        check(u.reg_read(UC_ARM_REG_R2), 7 if i & 2 else 5)
    print('Mode 1: 40 numbered objects, ExposureID/ContID 0..39, read 15/16, after-read 5/7, DEV 3')

    # Mode 1 NotifyDrawReview, after the optional trace. Distinguish
    # ContID from ExposureID, capture_id and the final count. No send.
    put(C+0x208, 73)
    put(C+0x5ac8, 904)
    u.reg_write(UC_ARM_REG_SP, SP-0x400)
    u.reg_write(UC_ARM_REG_R10, C)
    u.reg_write(UC_ARM_REG_R5, 4)
    segment(0x446b7e, 0x446be4)
    review = bytes(u.mem_read(SP-0x400+0x130, 20))
    check(unpack('<BxHIIII', review), (4, 0x1005, SEQ, 0xf000, 904, 39))
    put(C+0x208, 39)

    # Inject clock *results* only, never map or read a hardware register.
    # The per-object copy remains at 0x10. ExpEnd reloads the shared latch,
    # so a subsequent callback can change the computed interval in isolation.
    check(word(C+0xb6c), 0xfffffff0)
    put(C+0x12f0, 3)
    for tick, expected in ((0x10, 35), (0x20, 51)):
        call(0x44d2be, tick, stop=0x44d2d0)
        if tick == 0x10:
            call(0x459124, C, stop=0x45913a)
        u.reg_write(UC_ARM_REG_R4, C)
        segment(0x4410de, 0x4410f6)
        check((word(C+0xb48), word(C+0x665c)), (0x10, expected))
    print('ExpEnd: object tick unchanged, shared callback changes corrected interval 35 -> 51')

    # Model the proposed filter by calling the entry packer only five times.
    # Capture IDs are independent fixture inputs, NOT derived by the allocator.
    u.mem_write(0x155d54b, b'\x01')  # exercise optional pre-send counter
    prepared = 0
    for capture in range(900, 905):
        call(0xa6be50, SEQ, capture, PARAM, PARAM+16, stop=0xa6be8c)
        dest, src, length = (u.reg_read(reg) for reg in REGS[:3])
        check((dest, src, length), (SP-24, PARAM+16, 12))
        u.mem_write(dest, bytes(u.mem_read(src, length)))  # memcpy only
        msg = segment(0xa6be90, 0xa6bebc)
        check(unpack('<HHII', u.mem_read(msg, 12)), (4, 0x1017, SEQ, capture))
        check(u.reg_read(UC_ARM_REG_R1), 0x24)
        prepared += 1
    check(u.mem_read(0x155d549, 1)[0], prepared)

    # Skip cleanup, device control and tracing, preserving callee-saved
    # registers. No claim about side effects of the skipped calls. Count is
    # already latched in r9 before the first skipped call (0x4297f4).
    call(0x4297a4, 0, stop=0x4297f4)
    segment(0x4297f8, 0x429822)
    segment(0x429826, 0x429838)
    segment(0x42983c, 0x429876)
    msg = segment(0x42987a, 0x429896)
    check(unpack('<BxHIII', u.mem_read(msg, 16)), (4, 0x1007, SEQ, 0xf000, 40))
    print('5 x 1017 prepared, 1007 still reports 40; no notifications sent, no RAW captured')
    if ap is not None:
        check_group(ap, bytes(u.mem_read(msg, 16)), prepared, review)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stock_cp', type=Path)
    parser.add_argument('--stock-ap', type=Path, help='also check normal AP group closure in appFw.so')
    args = parser.parse_args()
    replay(args.stock_cp.read_bytes(), args.stock_ap.read_bytes() if args.stock_ap else None)
