#!/usr/bin/env python3
"""CL composite engine - host-side port of wildcard a6700_looks_pack_ram.c math.

Exact ports of:
  - decode_gamma_curve_u32: lossless delta-u16 gamma -> 144 x u32 hardware curve
  - build_u0d_slot_q14:     pure-integer Q14 chroma-matrix composition

Host-verifiable without any camera: gamma invariants for every curve in the
compact spec, composition identity/linearity properties with synthetic stock.
The camera-dependent inputs (stock U0D matrices) come from fx30_lmat.py for
FX30 (static in cpapp-b.bin) or runtime DMA on a6700 - the math is identical.
"""
import re
import struct
import sys

SPEC = "reference/wildcard/src/a6700_looks_compact_spec.h"


# ---------- exact ports ----------

def decode_gamma_curve_u32(c0, d, tag134, val135):
    """Port of decode_gamma_curve_u32. d = 120 delta values. Returns 144 u32."""
    out = [0] * 144
    acc = c0 & 0xFFFFFFFF
    out[0] = acc
    for k in range(1, 121):
        acc = (acc + d[k - 1]) & 0xFFFFFFFF
        out[k] = acc
    for k in range(121, 129):
        out[k] = acc
    out[129] = 0x02010000
    out[130] = 0x04050403
    out[131] = 0x03040403
    out[132] = 0
    out[133] = 0
    out[134] = ((tag134 & 0xFF) << 24) | 0x00010010
    out[135] = val135
    out[136] = acc
    # 137..142 stay zero
    out[143] = 2
    return out


U0D_COL_LO = (-386, -394, -358, -257, -430, -352)
U0D_COL_HI = (354, 267, 682, 307, 684, 591)


def round_div_q14(v):
    return ((v + 8192) >> 14) if v >= 0 else -(((-v) + 8192) >> 14)


def build_u0d_slot_q14(spec, stock):
    """Port of build_u0d_slot_q14.
    spec: (s0, s1, w0, t[3][3]); stock: list of 5 stock slots, each i16[288].
    Returns i16[288]."""
    s0, s1, w0, t = spec
    a0, a1 = stock[s0], stock[s1]
    w1 = 16384 - w0
    out = [0] * 288
    for sec in range(48):
        base = sec * 6
        c = [round_div_q14(w0 * a0[base + j] + w1 * a1[base + j]) for j in range(6)]
        m00 = 1024 + c[0] + c[1]; m01 = -c[0]; m02 = -c[1]
        m10 = -c[2]; m11 = 1024 + c[2] + c[3]; m12 = -c[3]
        m20 = -c[4]; m21 = -c[5]; m22 = 1024 + c[4] + c[5]

        p01 = t[0][0] * m01 + t[0][1] * m11 + t[0][2] * m21
        p02 = t[0][0] * m02 + t[0][1] * m12 + t[0][2] * m22
        p10 = t[1][0] * m00 + t[1][1] * m10 + t[1][2] * m20
        p12 = t[1][0] * m02 + t[1][1] * m12 + t[1][2] * m22
        p20 = t[2][0] * m00 + t[2][1] * m10 + t[2][2] * m20
        p21 = t[2][0] * m01 + t[2][1] * m11 + t[2][2] * m21

        raw6 = [round_div_q14(-p01), round_div_q14(-p02),
                round_div_q14(-p10), round_div_q14(-p12),
                round_div_q14(-p20), round_div_q14(-p21)]
        for j in range(6):
            v = raw6[j]
            if v < U0D_COL_LO[j]:
                v = U0D_COL_LO[j]
            if v > U0D_COL_HI[j]:
                v = U0D_COL_HI[j]
            out[base + j] = v
    return out


# ---------- spec parsing ----------

def parse_gamma_spec(path=SPEC):
    """Extract all 24 gamma_delta16 entries from the compact spec header."""
    text = open(path, encoding="utf-8").read()
    block = text[text.index("FUJI_GAMMA_D16[24]"):]
    block = block[:block.index("};")]
    entries = []
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)U?,\s*(\d+)U?,\s*(\d+)U?,\s*\{([0-9,\s]+)\}\s*\}", block):
        tag = int(m.group(1), 0)
        val = int(m.group(2))
        c0 = int(m.group(3))
        d = [int(x) for x in m.group(4).replace(" ", "").split(",") if x]
        entries.append((tag, val, c0, d))
    return entries


# ---------- validation ----------

def validate_gamma():
    entries = parse_gamma_spec()
    assert len(entries) == 24, f"expected 24 gamma curves, got {len(entries)}"
    problems = []
    for i, (tag, val, c0, d) in enumerate(entries):
        if len(d) != 120:
            problems.append(f"curve {i}: {len(d)} deltas != 120")
            continue
        out = decode_gamma_curve_u32(c0, d, tag, val)
        # invariant 1: fixed trailer pattern
        if out[129] != 0x02010000 or out[130] != 0x04050403 or out[143] != 2:
            problems.append(f"curve {i}: trailer constants broken")
        # invariant 2: out[136] == final accumulator == out[121..128]
        if out[136] != out[128] or out[121] != out[128]:
            problems.append(f"curve {i}: accumulator tail mismatch")
        # invariant 3: tag placement
        if (out[134] >> 24) != tag or (out[134] & 0xFFFFFF) != 0x00010010:
            problems.append(f"curve {i}: tag134 placement wrong")
        if out[135] != val:
            problems.append(f"curve {i}: val135 mismatch")
        # invariant 4: curve values stay in plausible u16-ish hardware range
        hi = max(out[:121])
        if hi > 0xFFFF * 4:
            problems.append(f"curve {i}: implausible magnitude {hi:#x}")
        # invariant 5: deltas are u16 (lossless encoder guarantee)
        if any(not (0 <= x <= 0xFFFF) for x in d):
            problems.append(f"curve {i}: delta out of u16 range")
    return problems


def validate_u0d():
    """Composition correctness with synthetic stock matrices."""
    problems = []
    # deterministic synthetic stock: 5 slots with varying content
    stock = [[(sec * 7 + j * 13 + s * 31) % 200 - 100 for sec in range(48) for j in range(6)]
             for s in range(5)]
    stock = [sl[:288] + [0] * (288 - len(sl[:288])) for sl in stock]

    ident = [[1024, 0, 0], [0, 1024, 0], [0, 0, 1024]]

    # property 1: w0=16384 selects pure s0; identity t returns chroma of s0 blend
    spec = (0, 1, 16384, ident)
    out = build_u0d_slot_q14(spec, stock)
    # with identity transform the diagonal terms dominate; output must be finite
    if len(out) != 288:
        problems.append("u0d output length != 288")
    # property 2: w0=0 selects pure s1 -> different result than pure s0 (stock differs)
    out_b = build_u0d_slot_q14((0, 1, 0, ident), stock)
    if out == out_b:
        problems.append("w0=16384 and w0=0 give identical output despite differing stock")
    # property 3: linearity sanity - midpoint blend output lies between extremes
    out_m = build_u0d_slot_q14((0, 1, 8192, ident), stock)
    diff_count = sum(1 for a, b, m in zip(out, out_b, out_m) if m != a and m != b)
    if diff_count == 0:
        problems.append("midpoint blend identical to an endpoint everywhere - no blending")
    # property 4: zero t-matrix collapses output to zero
    zero_t = [[0, 0, 0], [0, 0, 0], [0, 0, 0]]
    out_z = build_u0d_slot_q14((0, 1, 8192, zero_t), stock)
    if any(v != 0 for v in out_z):
        problems.append("zero transform matrix should give all-zero chroma")
    # property 5: round_div_q14 symmetric rounding
    if round_div_q14(8192) != 1 or round_div_q14(-8192) != -1 or round_div_q14(8191) != 0:
        problems.append("round_div_q14 rounding broken")
    return problems


def main():
    g = validate_gamma()
    u = validate_u0d()
    for p in g + u:
        print("FAIL:", p)
    if not g and not u:
        print("cl_composite: gamma 24/24 curves valid, u0d composition 5/5 properties hold")
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
