"""Offline regression for selected FX30 6.01 still-photo CP instructions.

Requires Unicorn 2 and a pinned FX30 cpapp-b.bin. No camera access, no OS,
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
DEVICE = 'db3a6565e77861a6bc4f485d29808869c64b076e9b406add9f7970743c7250e7'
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


def replay(image, ap=None, *, device=False):
    check(hashlib.sha256(image).hexdigest(), DEVICE if device else STOCK)
    u = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    # Only map the pages containing the routines and their inline switch tables.
    for page in (0x40b000, 0x427000, 0x428000, 0x429000, 0x42a000, 0x42c000,
                 0x433000, 0x435000, 0x436000,
                 0x441000, 0x446000, 0x44d000, 0x459000, 0xa37000, 0xa38000, 0xa63000,
                 0xa65000, 0xa66000, 0xa67000, 0xa6a000, 0xa6b000, 0xa6d000, 0xa6e000, 0xb68000):
        u.mem_map(page, 4096, UC_PROT_READ | UC_PROT_EXEC)
        u.mem_write(page, image[page-BASE:page-BASE+4096])
    for addr, size in ((0x1049000, 4096), (0x12bc000, 8192), (0x1547000, 4096),
                       (0x154c000, 4096), (0x155a000, 4096), (0x155d000, 4096),
                       (0x1594000, 4096), (0x15ce000, 4096), (0x1615000, 4096), (C, END-C)):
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

    # Real DMM operations on one synthetic Unit. Never execute an extent
    # release, free-ring update, transport, or an OS primitive.
    unit = TABLE + 0x100
    put(0x1594018, unit - 3*0x40)
    handle = 0x8000 | (7 << 10) | 3
    def seed(refs, delayed=0, state=1):
        u.mem_write(unit, pack('<IIBBBBHH', 0x50505, 99, refs, 0, delayed, 7, state, 1))

    def counts():
        return unpack('<BBBBHH', u.mem_read(unit+8, 8))

    seed(1)
    for kind, h in ((0x50504, handle), (0x50505, handle ^ 0x400), (0x50505, 0xffff)):
        check(call(0xb6894c, kind, h) != 0, True)
        check(counts(), (1, 0, 0, 7, 1, 1))
    check(call(0xb6894c, 0x50505, handle), 0)
    check(counts(), (2, 0, 0, 7, 1, 1))
    check(call(0xb68daa, handle), 0)
    check(counts(), (1, 0, 0, 7, 1, 1))
    seed(255)
    check(call(0xb6894c, 0x50505, handle) != 0, True)
    check(counts(), (255, 0, 0, 7, 1, 1))
    seed(1, delayed=2)
    check(call(0xb68daa, handle), 0)
    check(counts(), (0, 0, 2, 7, 4, 1))
    check(call(0xb68ee2, handle), 0)
    check(counts(), (0, 0, 1, 7, 4, 1))
    call(0xb68ee2, handle, stop=0xb68e92)
    check(counts(), (0, 0, 0, 7, 0, 1))
    print('DMM: share 1->2, Free OK still 1; delayed Free OK in state 4; state 0 BEFORE extent release')

    # Stage 4 retirement can reduce occupancy without unlinking the job.
    # An empty active list even follows the diagnostic path to a true return.
    stage, node = STATE + 0x200, STATE + 0x300
    put(stage+0x14, node)
    put(stage+0x1c, 1)
    put(stage+0x2c, 0x101)
    put(node+8, W)
    put(node+0x10, 0x10000)  # ordered retirement temporarily blocked
    check(call(0xa66f86, stage, W), 0)
    check((word(stage+0x1c), word(stage+0x2c), word(node+0x10)), (1, 1, 0x10001))
    put(stage+0x1c, 0)
    call(0xa66f86, stage, W, stop=0xa66fc0)
    check(segment(0xa66fc4, END), 1)  # skip logging only
    print('Stage 4: occupancy 0 with active count 1; empty-list diagnostic returns 1 if logger returns')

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

    # Standby inputs projected onto C, not a sample of an active exposure.
    unit1, unit2, unit4 = 0x50504, 0x50505, 0x5056e
    check((word(C+0x5ae4), word(C+0x5aec), word(C+0x38), word(C+0x910)), (0, 0, 0, 0))
    saved_flags = word(C+0x3c)
    put(C+0x3c, 3)
    u.mem_write(0x15ce498, b'\x01')
    check(call(0xa6da2c, C), 4)
    call(0x4271b4, C, stop=0x427282)  # before BurstCap, not just an equal result
    check((u.reg_read(UC_ARM_REG_R0), u.reg_read(UC_ARM_REG_R1)), (0, 4))
    check(segment(0x427282, END), unit2)
    put(C+0x910, 1)
    check(call(0x4271b4, C), unit1)
    put(C+0x5ae4, 1)  # bounded Mode 1 bypasses both helpers
    call(0x4271b4, C, stop=0x42724a)
    check(segment(0x42724a, END), unit2)
    put(C+0x5ae4, 0)
    put(C+0x910, 0)
    put(C+0x3c, saved_flags)
    u.mem_write(0x15ce498, b'\x00')
    for func, flag, expected in ((0x42c650, 0, [unit2, unit2, unit2, unit4]),
                                 (0x42c6a4, 0, [unit1, unit1, unit2, unit4]),
                                 (0x42c650, 1, [unit1, unit1, unit1, unit2]),
                                 (0x42c6a4, 1, [unit1, unit1, unit1, unit2])):
        check([call(func, flag, b) for b in (1, 3, 4, 15)], expected)
    check([call(0x42c404, a, b) for a in (0, 1) for b in (0, 1)], [0, 0, 0, 2])
    print('Mode 1 fixture: BurstCap(0,4) -> 0x50505; SingleCap can select the same unit')

    # Skip DMM. Supply a synthetic successful max-number response, then
    # inspect all three outgoing counters before each attempted notification.
    call(0x42aada, stop=0x42ab08)
    check(u.reg_read(UC_ARM_REG_R1), unit4)
    u.mem_write(SP+0xc, pack('<H', 6))
    segment(0x42ab14, 0x42ab20)
    alloc = free = 0
    for unit, weight in ((unit1, 1), (unit2, 2), (unit4, 4)):
        for op in (1, 2):
            call(0x42ab6c, op, unit, stop=0x42abc6)
            alloc += weight if op == 1 else 0
            free += weight if op == 2 else 0
            check(tuple(u.reg_read(r) for r in REGS[:3]), (alloc, free, 24))
    print('RAW ledger: max query 0x5056e, fixture 6 -> 24; weights 1/2/4, not frame counts')

    # Both MemQue indices, push-back then push-front. Supply only the node
    # allocator result; let stock code copy the keys and update both links.
    u.mem_write(0x1049730, image[0x1049730-BASE:0x1049778-BASE])
    put(0x1049738, 4)  # fixture: node pool not exhausted
    for index, head in enumerate((0x104974c, 0x1049760)):
        check(word(0x1049770+4*index), head-4)
        check(word(head-4), 0xd9c470)
        first = TABLE+0x200+index*0x20
        second = first+16
        for fn, node, key in ((0xa65606, first, 7), (0xa6564c, second, 8)):
            check(call(fn, index, 0, SEQ, key, stop=0xa658e6), 0x1049730)
            u.reg_write(UC_ARM_REG_R0, node)
            check(segment(0xa658ea, END), 1)
        check(unpack('<3I', u.mem_read(head, 12)), (second, first, 2))
        check(unpack('<4I', u.mem_read(first, 16)), (head, second, SEQ, 7))
        check(unpack('<4I', u.mem_read(second, 16)), (first, head, SEQ, 8))
        call(0xa65694, index, 0, SEQ, 7, stop=0xa656c4)  # tail, not head
        call(0xa65694, index, 0, SEQ+1, 8, stop=0xa656c4)
        check(call(0xa65694, index, 0, SEQ, 8, stop=0xa65742), 1)
    print('MemQue: both indices carry two links and two request keys per node')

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
    parser.add_argument('cp', type=Path)
    parser.add_argument('--device', action='store_true', help='require the pinned SDB CP image instead of stock')
    parser.add_argument('--stock-ap', type=Path, help='also check normal AP group closure in appFw.so')
    args = parser.parse_args()
    replay(args.cp.read_bytes(), args.stock_ap.read_bytes() if args.stock_ap else None, device=args.device)
