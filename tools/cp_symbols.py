#!/usr/bin/env python3
"""Extract a development symbol map from FX30 CP firmware cpapp-b.bin.

The CP image is a raw A32/Thumb-2 binary (NOT ELF): every VA equals
file_offset + 0x108000 (see reference/fx30-qemu/docs/analysis/
opengate-cp-image-contract.md).  There is no ELF symbol table, so this
tool reconstructs symbols from data the firmware itself embeds:

  * __PRETTY_FUNCTION__ signature strings  -> function entry VAs
      (EC_ASSERT/log calls reference them via LDR-literal pools or
      MOVW/MOVT immediate pairs; enclosing prologue gives the entry)
  * Log/error/message strings             -> function entry VAs
      (every code xref is attributed to its enclosing function; a
      function is named by the strings it references)
  * Itanium RTTI typeinfo name strings     -> typeinfo objects -> vtables
      -> virtual function VAs (class names demangled best-effort)
  * Command-class registries               -> command name -> handler VAs
      (stride-0x2c entries; +0x04 = RTTI name ptr, +0x14..+0x28 = funcs)

Outputs (default tools/out/):
  cpapp-b.symbols.txt   sorted 'VA<TAB>KIND<TAB>NAME' map
  cpapp-b.symbols.json  structured dump for tooling

Usage:
  python tools/cp_symbols.py [cpapp-b.bin] [--out DIR]
"""
import argparse
import bisect
import json
import os
import re
import struct
from collections import defaultdict

import numpy as np

BASE = 0x108000


# ---------------------------------------------------------------- strings
def extract_strings(data):
    out = []
    for m in re.finditer(rb"[\x20-\x7e]{4,}", data):
        out.append((m.start(), m.group().decode("ascii")))
    return out


# ------------------------------------------------------- demangle (best effort)
_STD = [
    ("Sa", "std::allocator<"), ("Sb", "std::basic_string<"),
    ("Ss", "std::string"), ("Si", "std::istream"),
    ("So", "std::ostream"), ("Sd", "std::iostream"), ("St", "std::"),
]
_PTR = {"P": "*", "K": "const ", "R": "&", "O": "&&", "G": "<"
        , "V": " volatile ", "U": "@"}


def demangle_nested(name):
    """Best-effort Itanium 'N...E' demangler -> 'A::B::C'."""
    if not name:
        return name
    pre = ""
    rest = name
    while rest and rest[0] in _PTR:
        pre += _PTR[rest[0]]
        rest = rest[1:]
    for k, v in _STD:
        if rest.startswith(k):
            tail = rest[len(k):]
            inner = demangle_nested(tail) if tail else ""
            return pre + v + inner
    if not rest.startswith("N"):
        return pre + rest
    body = rest[1:]
    if body.endswith("E"):
        body = body[:-1]
    parts = []
    i = 0
    while i < len(body):
        m = re.match(r"(\d+)", body[i:])
        if not m:
            parts.append(body[i:])
            break
        ln = int(m.group(1))
        i += len(m.group(1))
        parts.append(body[i:i + ln])
        i += ln
    return pre + "::".join(p for p in parts if p)


_TYPEINFO_RE = re.compile(r"^[PKROGVU]*N[0-9A-Za-z_]+E$")
_SIG_RE = re.compile(
    r"^(?:(?:virtual|static|inline|explicit)\s+)*"
    r"(?:[\w:<>]+[\s\*&]+)?"
    r"(~?[\w:]+)"
    r"\([^()]*(?:\([^()]*\)[^()]*)*\)"
    r"\s*(?:const)?\s*(?:noexcept)?\s*$"
)


def is_signature(s):
    if "::" not in s or "(" not in s:
        return False
    if not (s.endswith(")") or s.endswith("const")):
        return False
    return bool(_SIG_RE.match(s))


def u32_at(data, off):
    if 0 <= off <= len(data) - 4:
        return struct.unpack_from("<I", data, off)[0]
    return 0


def u16_at(data, off):
    if 0 <= off <= len(data) - 2:
        return struct.unpack_from("<H", data, off)[0]
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bin", nargs="?",
                    default="qemu/workspace/cpemu/sysroot-fx30/cp/cpapp-b.bin")
    ap.add_argument("--out", default="tools/out")
    args = ap.parse_args()

    data = open(args.bin, "rb").read()
    n = len(data)
    print("[*] image %d bytes, VA base %#x" % (n, BASE))

    # ---------------------------------------------------------- strings
    strs = extract_strings(data)
    print("[*] %d strings" % len(strs))
    str_va = {}
    for off, text in strs:
        str_va[off + BASE] = (off, text)
    str_va_arr = np.array(sorted(str_va), dtype=np.uint32)

    # ------------------------------------------- stage1: pointer xref index
    words = np.frombuffer(data[: n & ~3], dtype="<u4")
    hit_idx = np.nonzero(np.isin(words, str_va_arr))[0]
    refs_by_va = defaultdict(list)
    for k in hit_idx:
        refs_by_va[int(words[k])].append(int(k) * 4)
    print("[*] %d literal/data refs into strings" % len(hit_idx))

    # ------------------------------------------------- stage2: typeinfo/vtables
    ti_name_va = {}
    for va, (off, text) in str_va.items():
        if _TYPEINFO_RE.match(text):
            ti_name_va[va] = demangle_nested(text)
    print("[*] %d typeinfo-name candidates" % len(ti_name_va))

    prev_hist = defaultdict(int)
    ti_objs = []
    for va in ti_name_va:
        for p in refs_by_va.get(va, []):
            if p < 4:
                continue
            prev = u32_at(data, p - 4)
            prev_hist[prev] += 1
            ti_objs.append((p - 4, va, prev))
    common_prev = {w for w, c in prev_hist.items() if c >= 8}
    print("[*] typeinfo-vtable words: %s"
          % ", ".join("%#x(x%d)" % (w, prev_hist[w])
                      for w in sorted(common_prev)))

    ti_obj_set = set()
    class_vtables = []
    code_lo, code_hi = BASE, BASE + n

    def is_code_ptr(w):
        t = w & ~1
        return w != 0 and code_lo <= t < code_hi

    for obj_off, name_va, prev in ti_objs:
        if prev not in common_prev:
            continue
        obj_va = obj_off + BASE
        ti_obj_set.add(obj_va)
        for q in refs_by_va.get(obj_va, []):
            funcs = []
            r = q + 4
            while r + 4 <= n and len(funcs) < 64:
                w = u32_at(data, r)
                if not is_code_ptr(w):
                    break
                funcs.append(w)
                r += 4
            if len(funcs) >= 2:
                class_vtables.append((q + 4 + BASE, funcs,
                                      ti_name_va[name_va], name_va))
    print("[*] %d typeinfo objects, %d vtables"
          % (len(ti_obj_set), len(class_vtables)))

    # ------------------------------------- stage3: movw/movt immediate pairs
    hw = np.frombuffer(data[: n & ~1], dtype="<u2")
    hw1 = hw[:-1].astype(np.uint32)
    hw2 = hw[1:].astype(np.uint32)
    is_w = (hw1 & 0xFBF0) == 0xF240
    is_t = (hw1 & 0xFBF0) == 0xF2C0
    cand = np.nonzero(is_w | is_t)[0]
    c1 = hw1[cand]
    c2 = hw2[cand]
    imm16 = ((c1 & 0xF) << 12) | (((c1 >> 10) & 1) << 11) | \
            (((c2 >> 12) & 7) << 8) | (c2 & 0xFF)
    rd = (c2 >> 8) & 0xF
    kind_w = is_w[cand]
    last_w = {}
    movwt_refs = defaultdict(list)   # str_va -> [code file off]
    str_va_set = set(str_va)
    for j in range(len(cand)):
        p = int(cand[j]) * 2
        k = bool(kind_w[j])
        r = int(rd[j])
        im = int(imm16[j])
        if k:
            last_w[r] = (p, im)
        else:
            lw = last_w.get(r)
            if lw and 0 < p - lw[0] <= 40:
                val = (im << 16) | lw[1]
                if val in str_va_set:
                    movwt_refs[val].append(p)
            last_w.pop(r, None)
    print("[*] movw/movt string refs on %d strings" % len(movwt_refs))

    # A32 movw/movt (cond=1110): word&0xFFF00000 in {0xE3000000,0xE3400000}
    aw = words  # u32 view already loaded
    a_cand = np.nonzero(((aw & 0xFFF00000) == 0xE3000000) |
                        ((aw & 0xFFF00000) == 0xE3400000))[0]
    if len(a_cand):
        ac1 = aw[a_cand]
        aimm = ((ac1 >> 4) & 0xF000) | (ac1 & 0xFFF)
        ard = (ac1 >> 12) & 0xF
        akw = (ac1 & 0xFFF00000) == 0xE3000000
        last_aw = {}
        for j in range(len(a_cand)):
            p = int(a_cand[j]) * 4
            k = bool(akw[j])
            r = int(ard[j])
            im = int(aimm[j])
            if k:
                last_aw[r] = (p, im)
            else:
                lw = last_aw.get(r)
                if lw and 0 < p - lw[0] <= 40:
                    val = (im << 16) | lw[1]
                    if val in str_va_set:
                        movwt_refs[val].append(p)
                last_aw.pop(r, None)
    print("[*] after A32 movw/movt: %d strings" % len(movwt_refs))

    # --------------------------------------- stage4: prologue position index
    p16 = np.nonzero((hw & 0xFF00) == 0xB500)[0] * 2
    pw = np.nonzero((hw[:-1] == 0xE92D) & ((hw[1:] & 0x4000) != 0))[0] * 2
    # A32 push: u32 high half == 0xE92D (stmdb sp!) at 4-aligned offsets
    pa = np.nonzero((aw & 0xFFFF0000) == 0xE92D0000)[0] * 4
    prog = np.sort(np.concatenate([p16, pw, pa]))
    print("[*] %d prologue candidates" % len(prog))

    def func_start(code_off):
        i = bisect.bisect_right(prog, code_off) - 1
        return int(prog[i]) if i >= 0 else None

    # ---------------- LDR literal -> EA dicts (Thumb16, Thumb32.W, A32)
    # Thumb16 LDR: (hw&0xF800)==0x4800 ; ea=align4(pc+4)+imm8*4
    l16_pos = np.nonzero((hw & 0xF800) == 0x4800)[0] * 2
    if len(l16_pos):
        w16 = hw[l16_pos // 2].astype(np.uint32)
        pcva = l16_pos.astype(np.uint32) + BASE
        ea16 = ((pcva + 4) & ~np.uint32(3)) + (w16 & 0xFF) * 4
    else:
        ea16 = np.array([], dtype=np.uint32)
    ldr_ea = defaultdict(list)
    for p, ea in zip(l16_pos.tolist(), ea16.tolist()):
        ldr_ea[ea].append(p)

    # Thumb32 LDR.W literal: hw1 in {0xF8DF(+),0xF85F(-)}; hw2: Rt|imm12
    w1pos = np.nonzero((hw[:-1] == 0xF8DF) | (hw[:-1] == 0xF85F))[0] * 2
    if len(w1pos):
        hw2v = hw[w1pos // 2 + 1].astype(np.uint32)
        h1v = hw[w1pos // 2].astype(np.uint32)
        imm12 = hw2v & 0xFFF
        neg = h1v == 0xF85F
        pcva = w1pos.astype(np.uint32) + BASE
        basev = (pcva + 4) & ~np.uint32(3)
        ea32 = np.where(neg, basev - imm12, basev + imm12)
        for p, ea in zip(w1pos.tolist(), ea32.tolist()):
            ldr_ea[int(ea)].append(p)

    # A32 LDR literal: (w & 0xFFFF0000) in {0xE59F0000(+),0xE51F0000(-)}
    a_pos = np.nonzero(((aw & 0xFFFF0000) == 0xE59F0000) |
                       ((aw & 0xFFFF0000) == 0xE51F0000))[0] * 4
    if len(a_pos):
        awv = aw[a_pos // 4]
        imm12 = awv & 0xFFF
        neg = (awv & 0xFFFF0000) == 0xE51F0000
        pcva = a_pos.astype(np.uint32) + BASE
        basev = (pcva + 8) & ~np.uint32(3)
        eaA = np.where(neg, basev - imm12, basev + imm12)
        for p, ea in zip(a_pos.tolist(), eaA.tolist()):
            ldr_ea[int(ea)].append(p)
    print("[*] LDR literal EA map: %d entries" % len(ldr_ea))

    # ---------------- code-ref -> enclosing function -> string set
    # func_va -> set of string texts (only "meaningful" strings kept)
    func_strings = defaultdict(set)

    def meaningful(text):
        if len(text) < 6:
            return False
        if _TYPEINFO_RE.match(text):
            return False
        return any(c.isalpha() for c in text)

    # literal-pool consumers for every string VA
    n_lit_sites = 0
    for va, (soff, text) in str_va.items():
        if not meaningful(text):
            continue
        for r in refs_by_va.get(va, []):
            sites = ldr_ea.get(r + BASE)
            if not sites:
                continue
            for s in sites:
                n_lit_sites += 1
                fs = func_start(s)
                if fs is not None:
                    func_strings[fs + BASE].add(text)
    # movw/movt refs
    n_mw_sites = 0
    for va, sites in movwt_refs.items():
        text = str_va[va][1]
        if not meaningful(text):
            continue
        for s in sites:
            n_mw_sites += 1
            fs = func_start(s)
            if fs is not None:
                func_strings[fs + BASE].add(text)
    print("[*] %d LDR sites + %d MOVW/MOVT sites -> %d functions"
          % (n_lit_sites, n_mw_sites, len(func_strings)))

    # ------------------------------------------ signature precedence names
    sig_strings = {va: txt for va, (o, txt) in str_va.items()
                   if is_signature(txt)}
    sig_func = {}
    for va, txt in sig_strings.items():
        cands = set()
        for r in refs_by_va.get(va, []):
            for s in ldr_ea.get(r + BASE, []):
                cands.add(s)
        for s in movwt_refs.get(va, []):
            cands.add(s)
        for s in cands:
            fs = func_start(s)
            if fs is not None:
                sig_func.setdefault(fs + BASE, txt)
    print("[*] %d signature strings -> %d named functions"
          % (len(sig_strings), len(sig_func)))

    # ------------------------------------------------- stage5: cmd registries
    cmd_entries = []
    for va in ti_name_va:
        for p in refs_by_va.get(va, []):
            base_off = p - 4
            if base_off < 0 or base_off + 0x2c > n:
                continue
            if u32_at(data, p + 8) != 0:
                continue
            funcs = [u32_at(data, p + 0x10 + 4 * i) for i in range(6)]
            odd = sum(1 for f in funcs
                      if f and (f & 1) and code_lo <= (f & ~1) < code_hi)
            if odd >= 4:
                cmd_entries.append((base_off + BASE, va, funcs))
    print("[*] %d command-registry entries" % len(cmd_entries))

    # ------------------------------------------------------------- emit
    os.makedirs(args.out, exist_ok=True)
    lines = []
    lines.append("# cpapp-b.bin symbol map  VA=off+0x108000")
    lines.append("# generated by tools/cp_symbols.py")
    lines.append("# FUNC va <signature-or-log-strings> | VTBL | VT_FUNC | "
                 "CMD | TYPEINFO")

    # function names: signature wins; else joined strings (truncated)
    func_names = {}
    for fva, texts in func_strings.items():
        if fva in sig_func:
            func_names[fva] = sig_func[fva]
        else:
            # prefer longest informative strings, cap count
            ranked = sorted(texts, key=lambda t: (-len(t), t))[:3]
            func_names[fva] = " | ".join(ranked)[:180]

    vtbl_by_func = defaultdict(list)   # func va -> [(class,slot)]
    for va, funcs, cname, name_va in class_vtables:
        for i, f in enumerate(funcs):
            vtbl_by_func[f & ~1].append((cname, i))

    emit_rows = []
    for fva in sorted(func_names):
        name = func_names[fva]
        for cname, slot in vtbl_by_func.get(fva, []):
            emit_rows.append((fva, "VT_FUNC", "%s slot%d %s"
                              % (cname, slot, name)))
        if fva not in vtbl_by_func:
            emit_rows.append((fva, "FUNC", name))
    # vtables without resolved funcs still listed
    for va, funcs, cname, name_va in sorted(class_vtables):
        emit_rows.append((va, "VTBL", "%s  ; raw=%s"
                          % (cname, " ".join("%08x" % (f & ~1)
                                             for f in funcs[:8]))))
    for va in sorted(ti_obj_set):
        emit_rows.append((va, "TYPEINFO", ""))
    for base_va, name_va, funcs in sorted(cmd_entries):
        fl = " ".join("%08x" % (f & ~1) for f in funcs)
        emit_rows.append((base_va, "CMD", "%s handlers=%s" % (
            demangle_nested(str_va[name_va][1]), fl)))

    lines += ["%08x\t%s\t%s" % r for r in sorted(emit_rows)]
    txt_path = os.path.join(args.out, "cpapp-b.symbols.txt")
    with open(txt_path, "w") as f:
        f.write("\n".join(lines) + "\n")

    js = {
        "base": BASE, "image_size": n,
        "counts": {
            "strings": len(strs),
            "string_refs": int(len(hit_idx)),
            "typeinfo_names": len(ti_name_va),
            "typeinfo_objects": len(ti_obj_set),
            "vtables": len(class_vtables),
            "signature_strings": len(sig_strings),
            "named_functions": len(func_names),
            "command_entries": len(cmd_entries),
            "ldr_ea_entries": len(ldr_ea),
            "prologues": int(len(prog)),
        },
        "functions": [{"va": "%08x" % k, "name": v}
                      for k, v in sorted(func_names.items())],
        "vtables": [{"va": "%08x" % v, "class": c,
                     "funcs": ["%08x" % (f & ~1) for f in fl]}
                    for v, fl, c, _ in sorted(class_vtables)],
        "commands": [{"va": "%08x" % b, "name": str_va[nv][1],
                      "demangled": demangle_nested(str_va[nv][1]),
                      "handlers": ["%08x" % (f & ~1) for f in fl]}
                     for b, nv, fl in sorted(cmd_entries)],
        "typeinfo_names": {"%08x" % k: v for k, v in
                           sorted(ti_name_va.items())},
    }
    js_path = os.path.join(args.out, "cpapp-b.symbols.json")
    with open(js_path, "w") as f:
        json.dump(js, f, indent=1)
    print("[+] wrote %s (%d lines) and %s"
          % (txt_path, len(lines), js_path))


if __name__ == "__main__":
    main()
