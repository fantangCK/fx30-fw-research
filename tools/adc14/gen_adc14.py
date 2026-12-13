#!/usr/bin/env python3
"""ADC14 enum-table design definitions and header generator (FX30 6.01).

The stills-mode enum->sensor-mode lookup table sits inside the loaded cpapp-b.bin
image at CP VA 0x220dc4 (file offset 0x118dc4; VA = file offset + 0x108000):

    enum 1 -> 0xa000   full-size 6192x4128, row period 14.444us (ADC14 candidate)
    enum 2 -> 0xa100   full-size 6192x4128, row period  6.111us (ADC12)
    enum 3 -> 0xa001   virtual modes (not in the 31-entry selector table)
    enum 4 -> 0xa002
    enum 5 -> 0xa101
    enum 6 -> 0xa102

The whole table plus the surrounding code tails fits the single 64-byte cache
line at 0x220dc0, so every write is one line, read-modify-written by the kit's
proven level-16 engine (readcheck.c levels 16/17, same shape as the L16/S16/K16
steps that run on real FX30s).

Designs (kind ram_words, same schema as modding/designs/*.json of the kit):

  adc14a000_fx30_v1   force ADC14 candidate: entry[1] 0xa100 -> 0xa000.
                      After it, enum 1 and enum 2 both select 0xa000, so any
                      capture type using either entry gets the slower readout.
  adc12a100_fx30_v1   force ADC12 control:   entry[0] 0xa000 -> 0xa100.
  adc14stock_fx30_v1  restore stock from ANY forced or mixed state in one pass:
                      entry[0] back to 0xa000, entry[1] back to 0xa100.

Strictness: the force designs guard every byte they do not write (the other
real entry, the four virtual entries, the function tail before and the function
head after), so a force refuses unless the rest of the table is stock. The
restore design needs no such strictness on entries 0/1 themselves (they are its
sites) but keeps the same location guards. Pass-1 of the level-16 engine accepts
each site in either state, which makes restore correct from stock, either
forced state, or both.

Every stock/guard byte is verified against cpapp-b.bin here, offline, before a
build can happen. Run:

  python tools/adc14/gen_adc14.py            writes gen/expected_*.h + designs/*.json
"""
import hashlib
import json
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
GEN = HERE / "gen"
DESIGNS = HERE / "designs"
BASE = 0x108000

CPAPP_CANDIDATES = [
    HERE.parents[1] / "qemu" / "workspace" / "archive-2026-12" / "cpapp-b-stock.bin",
    HERE.parents[1] / "qemu" / "output" / "dbg15" / "cp" / "cpapp-b.bin",
    HERE.parents[1] / "qemu" / "workspace" / "archive-2026-12" / "cpapp-b.bin",
]
CPAPP_SHA256 = "2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247"


def load_image():
    import os
    env = os.environ.get("FX30_CPAPP")
    paths = [Path(env)] if env else []
    paths += CPAPP_CANDIDATES
    for p in paths:
        if p.is_file():
            data = p.read_bytes()
            sha = hashlib.sha256(data).hexdigest()
            if sha != CPAPP_SHA256:
                raise SystemExit(f"{p}: sha256 {sha[:16]}... != pinned {CPAPP_SHA256[:16]}... (not the FX30 6.01 image)")
            print(f"image: {p} ({len(data)} bytes, sha256 {sha[:16]}...)")
            return data
    raise SystemExit("cpapp-b.bin not found; set FX30_CPAPP or restore qemu/workspace/archive-2026-12/cpapp-b.bin")


def va(off):
    return off + BASE


# ---------------------------------------------------------------- byte layout
# The 64-byte cache line at file 0x118dc0 (VA 0x220dc0):
#   +0x00  70 47 00 bf   bx lr; nop            tail of the enum-map function 0x220dac
#   +0x04  entry[0] = 0x0000a000  (enum 1)
#   +0x08  entry[1] = 0x0000a100  (enum 2)
#   +0x0c  entry[2] = 0x0000a001  virtual modes: never written by these designs
#   +0x10  entry[3] = 0x0000a002
#   +0x14  entry[4] = 0x0000a101
#   +0x18  entry[5] = 0x0000a102
#   +0x1c  f0 b5 03 af ...        head of the next function 0x220ddc (stills-capture setup)

LINE_FILE_OFF = 0x118DC0
E0_FILE_OFF = 0x118DC4                      # entry[0]
E1_FILE_OFF = 0x118DC8                      # entry[1]

A000 = struct.pack("<I", 0xA000)
A100 = struct.pack("<I", 0xA100)

FUNC_TAIL = bytes.fromhex("704700bf")                       # bx lr; nop
VIRTUAL_ENTRIES = b"".join(struct.pack("<I", v) for v in (0xA001, 0xA002, 0xA101, 0xA102))
FUNC_HEAD16 = bytes.fromhex("f0b503af2de9000705460c46e96d8e68")

TITLE = {
    "adc14a000_fx30_v1": "ADC14 candidate force: stills-mode enum entry[1] 0xa100 -> 0xa000 (enum 1 and 2 both select the slow-readout full-size mode)",
    "adc12a100_fx30_v1": "ADC12 control force: stills-mode enum entry[0] 0xa000 -> 0xa100 (enum 1 and 2 both select the fast-readout full-size mode)",
    "adc14stock_fx30_v1": "ADC14 test restore: enum entry[0] back to 0xa000 and entry[1] back to 0xa100, from any forced or mixed state",
}

WHAT = {
    "entry0": "enum 1 (stills full-size candidate) sensor-mode id",
    "entry1": "enum 2 (stills full-size candidate) sensor-mode id",
}


def site(addr_file, old, new, what):
    return {"ram_address": hex(va(addr_file)), "old": old.hex(), "new": new.hex(), "what": what}


def guard(addr_file, byts, what):
    return {"ram_address": hex(va(addr_file)), "bytes": byts.hex(), "what": what}


def make_designs():
    tail = guard(LINE_FILE_OFF, FUNC_TAIL, "4-byte function tail before the enum table (bx lr; nop)")
    head = guard(LINE_FILE_OFF + 0x1C, FUNC_HEAD16, "16-byte stock code guard: head of the stills-capture setup function after the table")
    virt = guard(LINE_FILE_OFF + 0x0C, VIRTUAL_ENTRIES, "enum entries 3-6 (virtual modes a001/a002/a101/a102) must stay stock; these designs never write them")
    e0_stock = guard(E0_FILE_OFF, A000, "entry[0] stock 0xa000: a force may only run on an otherwise-stock table")
    e1_stock = guard(E1_FILE_OFF, A100, "entry[1] stock 0xa100: a force may only run on an otherwise-stock table")
    return {
        "adc14a000_fx30_v1": {
            "design": "adc14a000_fx30_v1",
            "build": "fx30_601",
            "camera": "ILME-FX30 (FX30), firmware 6.01",
            "kind": "ram_words",
            "title": TITLE["adc14a000_fx30_v1"],
            "verification_status": "Static-verified against cpapp-b.bin 6.01 only; NOT yet run on any camera.",
            "artifact_sha256": CPAPP_SHA256,
            "sites": [site(E1_FILE_OFF, A100, A000, "entry[1] 0xa100 -> 0xa000: " + WHAT["entry1"])],
            "guards": [tail, e0_stock, virt, head],
            "restore": "adc14stock_fx30_v1, or a cold boot (battery out for 10 seconds)",
        },
        "adc12a100_fx30_v1": {
            "design": "adc12a100_fx30_v1",
            "build": "fx30_601",
            "camera": "ILME-FX30 (FX30), firmware 6.01",
            "kind": "ram_words",
            "title": TITLE["adc12a100_fx30_v1"],
            "verification_status": "Static-verified against cpapp-b.bin 6.01 only; NOT yet run on any camera.",
            "artifact_sha256": CPAPP_SHA256,
            "sites": [site(E0_FILE_OFF, A000, A100, "entry[0] 0xa000 -> 0xa100: " + WHAT["entry0"])],
            "guards": [tail, e1_stock, virt, head],
            "restore": "adc14stock_fx30_v1, or a cold boot (battery out for 10 seconds)",
        },
        "adc14stock_fx30_v1": {
            "design": "adc14stock_fx30_v1",
            "build": "fx30_601",
            "camera": "ILME-FX30 (FX30), firmware 6.01",
            "kind": "ram_words",
            "title": TITLE["adc14stock_fx30_v1"],
            "verification_status": "Static-verified against cpapp-b.bin 6.01 only; NOT yet run on any camera.",
            "artifact_sha256": CPAPP_SHA256,
            "sites": [
                site(E0_FILE_OFF, A100, A000, "entry[0] back to 0xa000 (stock)"),
                site(E1_FILE_OFF, A000, A100, "entry[1] back to 0xa100 (stock)"),
            ],
            "guards": [tail, virt, head],
            "restore": "this is the restore design; a cold boot (battery out for 10 seconds) also returns the table to stock",
        },
    }


def hx(bs):
    return ", ".join("0x%02x" % b for b in bs)


def write_lf(path, text):
    with open(path, "w", encoding="utf8", newline="\n") as f:
        f.write(text)


def verify_image(image):
    """Every constant this generator uses, checked against the firmware file."""
    line = image[LINE_FILE_OFF:LINE_FILE_OFF + 64]
    assert line[0:4] == FUNC_TAIL, "function tail mismatch"
    assert struct.unpack_from("<6I", line, 4) == (0xA000, 0xA100, 0xA001, 0xA002, 0xA101, 0xA102), "enum entries mismatch"
    assert line[0x1C:0x1C + 16] == FUNC_HEAD16, "next function head mismatch"
    assert len(image) == 17220776, "image size mismatch"
    print(f"verified: enum table line at file {LINE_FILE_OFF:#x} (VA {va(LINE_FILE_OFF):#x}), "
          f"entries a000/a100/a001/a002/a101/a102, one 64-byte cache line")


def words_header(name, d, image):
    sites = [(int(s["ram_address"], 16), bytes.fromhex(s["old"]), bytes.fromhex(s["new"])) for s in d["sites"]]
    guards = [(int(g["ram_address"], 16), bytes.fromhex(g["bytes"])) for g in d["guards"]]
    assert sites and all(len(o) == len(n) == 4 and o != n and a % 4 == 0 for a, o, n in sites), name
    assert guards and all(0 < len(b) <= 16 for a, b in guards), name
    image_holds_new = name.startswith("adc14stock")   # the restore design's FROM bytes are the forced state; its TO bytes are stock
    for a, o, n in sites:
        expect = n if image_holds_new else o
        assert image[a - BASE:a - BASE + 4] == expect, f"{name}: site {a:#x} stock bytes not in the image"
    for a, b in guards:
        assert image[a - BASE:a - BASE + len(b)] == b, f"{name}: guard {a:#x} bytes not in the image"
    assert not any(a < sa + 4 and sa < a + len(b) for a, b in guards for sa, _, _ in sites), "a guard overlaps a site"
    # every write must land inside the single cache line 0x220dc0..0x220dff, the level-16 engine writes whole lines
    for a, _o, _n in sites:
        assert a >= va(LINE_FILE_OFF) and a + 4 <= va(LINE_FILE_OFF) + 64, f"{name}: site {a:#x} outside the table's cache line"
    out = [f"/* Generated by tools/adc14/gen_adc14.py from designs/{name}.json (FX30 6.01). Do not edit. */",
           f"/* Enum-table word design (cpapp-b.bin 6.01): {len(sites)} site(s), {len(guards)} guard(s). {TITLE[name]} */",
           f'#define WORDS_DESIGN "{name}"',
           "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
           "static const struct ram_word ram_words[] = {"]
    out += ["    { 0x%x, { %s }, { %s } }," % (a, hx(o), hx(n)) for a, o, n in sites]
    out += ["};", "/* bytes beside the sites that must be as listed before anything is written */",
            "struct ram_guard { u32 address; u32 len; u8 bytes[16]; };",
            "static const struct ram_guard ram_guards[] = {"]
    out += ["    { 0x%x, %d, { %s } }," % (a, len(b), hx(b.ljust(16, b"\0"))) for a, b in guards]
    out += ["};"]
    write_lf(GEN / f"expected_words_{name}.h", "\n".join(out) + "\n")
    return len(sites), len(guards)


def main():
    image = load_image()
    verify_image(image)
    GEN.mkdir(exist_ok=True)
    DESIGNS.mkdir(exist_ok=True)
    for name, d in make_designs().items():
        write_lf(DESIGNS / f"{name}.json", json.dumps(d, indent=1) + "\n")
        n_s, n_g = words_header(name, d, image)
        print(f"  designs/{name}.json + gen/expected_words_{name}.h: {n_s} site(s), {n_g} guard(s)")
    print("done. Next: python tools/adc14/build_adc14.py")


if __name__ == "__main__":
    sys.exit(main())
