#!/usr/bin/env python3
# cpapp-b.bin VPH panel color / MonitorLut static analysis (stage 2+3).
# Ground truth: VA = file_offset + 0x108000 (opengate-cp-image-contract.md).
# Run inside WSL: python3 lcd-vph-analyze.py /root/fx30/fx30-qemu/runtime/analysis/menu-root/cp/cpapp-b.bin
import sys, struct
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB, CS_MODE_ARM
from capstone.arm import ARM_OP_MEM, ARM_OP_IMM, ARM_REG_PC, ARM_INS_ADR, ARM_INS_POP

BASE = 0x108000

def va(off):
    return off + BASE

def off(v):
    return v - BASE

path = sys.argv[1] if len(sys.argv) > 1 else "/root/fx30/fx30-qemu/runtime/analysis/menu-root/cp/cpapp-b.bin"
data = open(path, "rb").read()
mv = memoryview(data)
n = len(data)

# ---- key string file offsets (stage-1 scan results) ----
STRINGS = {
    0x9a50c: "SendVDF_SetMonitorLut",
    0xaf688: "SendVDF_SetPanelColor ERR_FATAL",
    0x9d25c: "SendVDF_SetPanelOut",
    0x9d360: "SendVDF_SetPanelColorMode ERR_FATAL",
    0x97738: "SET_LUT PARAM_ERR PanelEvf",
    0xa44d0: "RcvPrm SetPanelOut LcdColorMode",
    0xaf9600: "sym_VdfDisplayCmdSetMonitorLut",
    0xaf9780: "sym_VdfDisplayCmdSetPanelColorTemperature",
    0xab8fb: "panel_color = 0x%x log",
    0x216ff0: "CheckSetMonitorLutOn",
    0xaa0b4: "MSG_ID_INFRABB_VIDEO_DISP_SET_PANEL_COLOR",
    0x23dd8: "ADJ_CMD_AVBB_PANELEVF_PNL_W_WB_G_2BYTE",
}
STR_VAS = {va(o): name for o, name in STRINGS.items()}

# ---- pass 1: literal-pool scan: any 4-byte LE word equal to a string VA ----
print("=== pass1: literal-pool xrefs to string VAs (VA=off+0x108000) ===")
lit_hits = {}  # str_va -> list of file offsets of the literal word
targets = set(STR_VAS)
pos = 0
while pos < n - 4:
    w = mv[pos] | (mv[pos+1] << 8) | (mv[pos+2] << 16) | (mv[pos+3] << 24)
    if w in targets:
        lit_hits.setdefault(w, []).append(pos)
    pos += 2  # literal pools are 4-aligned but cheap enough to scan all even
for v, name in STR_VAS.items():
    hs = lit_hits.get(v, [])
    print("  VA %#x %-42s litrefs=%d %s" % (v, name, len(hs), ["%#x" % h for h in hs[:6]]))

# ---- pass 2: movw/movt scan for string VAs ----
print("=== pass2: movw/movt xrefs ===")
events = []
for pos in range(0, n - 4, 2):
    hw1 = mv[pos] | (mv[pos+1] << 8)
    t = hw1 & 0xFBF0
    if t == 0xF240 or t == 0xF2C0:
        hw2 = mv[pos+2] | (mv[pos+3] << 8)
        i = (hw1 >> 10) & 1
        imm4 = hw1 & 0xF
        imm3 = (hw2 >> 12) & 7
        rd = (hw2 >> 8) & 0xF
        imm8 = hw2 & 0xFF
        imm16 = (imm4 << 12) | (i << 11) | (imm3 << 8) | imm8
        events.append((pos, "w" if t == 0xF240 else "t", rd, imm16))
mm_hits = {}
for idx, (pos, kind, rd, imm16) in enumerate(events):
    if kind != "w":
        continue
    for j in range(idx + 1, min(idx + 8, len(events))):
        p2, k2, rd2, imm16b = events[j]
        if p2 - pos > 20:
            break
        if k2 == "t" and rd2 == rd:
            val = (imm16b << 16) | imm16
            if val in targets:
                mm_hits.setdefault(val, []).append(pos)
            break
for v, name in STR_VAS.items():
    hs = mm_hits.get(v, [])
    print("  VA %#x %-42s movwt=%d %s" % (v, name, len(hs), ["%#x" % h for h in hs[:6]]))

# ---- pass 3: for each xref site, find enclosing function and disassemble ----
md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
md.detail = True

def disasm_window(foff, back=0x300, fwd=0x500, maxins=400):
    """disassemble thumb code around file offset, return list of insn"""
    start = max(0, foff - back) & ~1
    out = []
    pos = start
    end = min(n, foff + fwd)
    while pos < end - 4 and len(out) < maxins:
        chunk = bytes(mv[pos:pos + 16])
        insns = list(md.disasm(chunk, va(pos), count=1))
        if not insns:
            pos += 2
            continue
        insn = insns[0]
        out.append(insn)
        pos += insn.size
    return out

def find_prologue(foff, maxback=0x600):
    """scan backwards for push {...lr} prologue (thumb)"""
    start = max(0, foff - maxback) & ~1
    pos = start
    last_push = None
    while pos < foff:
        hw = mv[pos] | (mv[pos+1] << 8)
        # push {..., lr}: 0xb5xx ; push.w: e92d 4xxx
        if (hw & 0xFF00) == 0xB500:
            last_push = pos
        elif hw == 0x2DE9:  # e92d little-endian first halfword
            hw2 = mv[pos+2] | (mv[pos+3] << 8)
            if hw2 & 0x4000:
                last_push = pos
        pos += 2
    return last_push

print()
print("=== pass3: enclosing-function analysis of xref sites ===")
interesting = []  # (str_va, xref_file_off, func_file_off)
for v, name in STR_VAS.items():
    sites = []
    for h in lit_hits.get(v, []):
        sites.append(("lit", h))
    for h in mm_hits.get(v, []):
        sites.append(("movwt", h))
    for kind, h in sites[:3]:
        # for literal refs, the consuming LDR is usually BEFORE the pool (pc-relative forward)
        # scan a window around the hit for the function start
        pro = find_prologue(h)
        print("  %s xref %-6s @ file %#x (VA %#x)  prologue~%s" %
              (name, kind, h, va(h), ("%#x" % pro) if pro else "NONE"))
        if pro is not None:
            interesting.append((v, name, kind, h, pro))

# ---- pass 4: deep disassembly of the most interesting functions ----
# pick: SET_LUT PARAM_ERR consumer + SendVDF_SetMonitorLut consumer + panel_color consumer
print()
print("=== pass4: function bodies — constants, MMIO/DRAM refs, copy sizes ===")

def analyze_function(pro_off, label, maxins=240):
    print("--- func @ file %#x VA %#x  [%s] ---" % (pro_off, va(pro_off), label))
    pos = pro_off
    count = 0
    consts = []
    while count < maxins and pos < n - 4:
        chunk = bytes(mv[pos:pos + 16])
        insns = list(md.disasm(chunk, va(pos), count=1))
        if not insns:
            pos += 2
            continue
        insn = insns[0]
        count += 1
        line = "  %#x: %s %s" % (insn.address, insn.mnemonic, insn.op_str)
        # collect pc-relative literal loads
        for op in insn.operands:
            if op.type == ARM_OP_MEM and op.mem.base == ARM_REG_PC:
                pc = (insn.address + 4) & ~3
                ea = pc + op.mem.disp
                eo = off(ea)
                if 0 <= eo < n - 4:
                    w = mv[eo] | (mv[eo+1] << 8) | (mv[eo+2] << 16) | (mv[eo+3] << 24)
                    line += "   ; lit[%#x]=%#x" % (ea, w)
                    consts.append(w)
        # flag interesting immediates
        interesting_imm = []
        for op in insn.operands:
            if op.type == ARM_OP_IMM:
                iv = op.imm
                if iv in (0x21, 0x42, 0x12, 0x84, 0x198, 33, 66, 18, 132) or \
                   (0xF0000000 <= iv) or (0x200 <= iv <= 0x600):
                    interesting_imm.append(hex(iv))
        if interesting_imm:
            line += "   ; imm " + ",".join(interesting_imm)
        print(line)
        pos += insn.size
        # stop at pop {...pc} or bx lr after at least 20 insns
        if count > 20 and (insn.id == ARM_INS_POP and "pc" in insn.op_str or insn.mnemonic == "bx" and insn.op_str == "lr"):
            break
        # stop on unconditional branch out (blx to far etc.) — keep simple: cap only
    return consts

# de-dup prologues
seen = set()
for v, name, kind, h, pro in interesting:
    if pro in seen:
        continue
    seen.add(pro)
    if len(seen) > 8:
        break
    analyze_function(pro, "%s via %s" % (name, kind))
    print()
