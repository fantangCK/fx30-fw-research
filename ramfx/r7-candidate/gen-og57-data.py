# SPDX-License-Identifier: GPL-3.0-only
# Regenerate modules/menu/og57-data.h for FX30 6.01: the 5.7K state
# (og57n sensor + ogfile57r300m1_v4 encoder), parallel to gen-og4-data.py.
import ast
import hashlib
import json
import re
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HELPER = ROOT / "reference/fx30-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check/helper"
XMLROOT = ROOT / "reference/fx30-open-gate-test/contrib/fx30_nrt_xml"
ARCHIVE = Path("/root/fx30/fx30-qemu/runtime/analysis/ramfx-native-hd-os-20261213-190333-f3Hr.cpio")
OUT = Path(__file__).resolve().parent / "modules/menu/og57-data.h"


def stock(path):
    with ARCHIVE.open("rb") as f:
        b = subprocess.check_output(["cpio", "-i", "--quiet", "--to-stdout", "./" + path, path], stdin=f)
    assert b
    return b


def header(path):
    return path.read_bytes().decode()


def array(src, name):
    a = re.search(r"\b" + name + r"\[.*?=\s*(\{.*?\});", src, re.DOTALL)[1]
    return ast.literal_eval(re.sub(r"/\*.*?\*/", "", a).replace("{", "[").replace("}", "]"))


cp = stock("cp/cpapp-b.bin")
assert hashlib.sha256(cp).hexdigest() == "2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247"
av = stock("system/av-cam.bin")
lm = stock("usr/lib/libmpr.so")
assert hashlib.sha256(av).hexdigest() == "35a17d2db0131a1c2a83f29a11722b69924ea70eae801ff69d343cecddded8a3"
assert hashlib.sha256(lm).hexdigest() == "2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce"

data = bytearray()
src = header(HELPER / "expected_sites_og57n_fx30_v1.h")
for a, n, i in re.findall(r"\{ (0x\w+), (\d+), site(\d+)_old", src):
    a, n = int(a, 16), int(n)
    old, new = [bytes(array(src, "site" + i + t)) for t in ("_old", "_new")]
    assert len(old) == len(new) == n and cp[a - 0x108000:a - 0x108000 + n] == old
    data += struct.pack("<IH", a, n) + old + new
assert i == "8"
offs = array(src, "rec_offs")
assert len(offs) == 24 and max(offs) < 352
data += struct.pack("<24H", *offs)
for i, mode in enumerate(array(src, "rec_modes")):
    data += struct.pack("<I", mode)
    for k in ["rec_stock", "rec_new"]:
        variants = array(src, k)[i]
        assert variants[0] != variants[1]
        data += bytes(variants[1])
assert i == 4
start = len(data)

src57 = header(HELPER / "expected_mp_ogfile57r300m1_fx30_v4.h")
rows57 = {}
for sec in ["mp_av", "mp_lm"]:
    rows = []
    for a, n, kind, x, y in array(src57, sec):
        rows.append((a, n, kind, bytes(x[:n]), bytes(y[:n])))
    rows57[sec] = rows

split = 0
for name, path in [("mp_av", av), ("mp_lm", lm)]:
    rows = rows57[name]
    print(name, len(rows), "rows", sum(1 for r in rows if r[2]), "changes")
    for a, n, kind, x, y in rows:
        assert 0 < n <= 16 and path[a:a + n] == x, (hex(a), path[a:a + n].hex(), x.hex())
        if name == "mp_av":
            assert 0x390000 <= a <= 0x3cf000 - n
        data += struct.pack("<IBB", a, n, kind) + x + (y if kind else b"")
    if name == "mp_av":
        split = len(data)

# Same NRT metadata and in-camera playback rows as the 4K OG transaction,
# unless the 5.7K encoder design already covers the site.
used = set()
for a, n, kind, x, y in rows57["mp_lm"]:
    used.update(range(a, a + n))
for filename, play in [("nrt_xml_fx30_601_guarded.json", False), ("mp4_3x2_fx30_601.json", True)]:
    doc = json.loads((XMLROOT / filename).read_bytes())
    items = [r for r in doc["patches"] if not play or r["kind"].startswith("L4-play-")]
    guards = [r for r in doc["guards"] if not play or r["file_off"] in ("0x22234c", "0x22236c")]
    assert (len(items), len(guards)) == ((2, 2) if play else (14, 4))
    skipped = 0
    for r in guards + items:
        a = int(r["file_off"], 16)
        old = bytes.fromhex(r.get("old", r.get("bytes")))
        new = bytes.fromhex(r.get("new", ""))
        n = len(old)
        assert r["binary"] == "libmpr.so" and 0 < n <= 16 and old == lm[a:a + n]
        assert not new or (n == len(new) == 4 and a % 4 == 0)
        if used.intersection(range(a, a + n)):
            # A guard row fully covered by the encoder design is redundant.
            assert not new, hex(a)
            skipped += 1
            continue
        used.update(range(a, a + n))
        # 5.7K variant of the NRT hook: while the mode owns recording every
        # clip is 5760x3840, so the width load becomes a 5760 constant and
        # the 2560 height constant becomes 3840.
        if a == 0x250298 and new == bytes.fromhex("84ba4079"):
            new = bytes.fromhex("04d08252")
            print("nrt width: mov w4, #0x1680 (5760)")
        if a == 0x2502b8 and new == bytes.fromhex("06408152"):
            new = bytes.fromhex("06e08152")
            print("nrt height: mov w6, #0xf00 (3840)")
        if a == 0x22235c and new == bytes.fromhex("01e08152"):
            new = bytes.fromhex("01d08252")
            print("L4-play width: mov w1, #0x1680 (5760)")
        if a == 0x222360 and new == bytes.fromhex("0140a172"):
            new = bytes.fromhex("01e0a172")
            print("L4-play height: movk w1, #0xf00, lsl #16 (3840)")
        data += struct.pack("<IBB", a, n, int(bool(new))) + old + new
    print(filename, len(items), "changes", len(guards), "guards", skipped, "covered")

# pbmpr CompareResolution, as in the 4K OG transaction.
a = 0x17febc
old = bytes.fromhex("e0179f1a")
new = bytes.fromhex("e0379f1a")
assert lm[a:a + 4] == old
if used.intersection(range(a, a + 4)):
    print("pbmpr cmp_res already covered by encoder design")
else:
    used.update(range(a, a + 4))
    data += struct.pack("<IBB", a, 4, 1) + old + new
    print("pbmpr cmp_res playback row added")

# 5.7K playback: neutralize the width equality in CompareResolution's 4K case.
# Width 5760 cannot be an imm12 compare operand; while the mode owns recording
# every 4K-classified clip is genuine, so subs wzr,w3,w3 (always Z) is safe.
a = 0x17fec0
old = bytes.fromhex("7f003c71")
new = bytes.fromhex("7f00036b")
assert lm[a:a + 4] == old, lm[a:a + 4].hex()
assert not used.intersection(range(a, a + 4))
used.update(range(a, a + 4))
data += struct.pack("<IBB", a, 4, 1) + old + new
print("pbmpr cmp_res width neutralized for 5.7K")

z = bytearray()
i = 0
while i < len(data):
    k = data.rfind(data[i:i + 5], 0, i)
    if k < 0 or len(data) - i < 5:
        z.append(data[i])
        if data[i] == 255:
            z.append(0)
        i += 1
        continue
    n = 5
    while n < 255 and i + n < len(data) and data[k + n] == data[i + n]:
        n += 1
    z += struct.pack("<BBH", 255, n, i - k)
    i += n
print("packed", len(data), len(z))
OUT.write_text(
    "/* Generated by gen-og57-data.py from FX30 og57n and ogfile57r300m1_v4. */\n"
    f"enum {{ AP57={start}, LM57={split}, END57={len(data)} }};\n"
    "static const unsigned char packed57[]={" + ",".join(map(str, z)) + "};\n"
)
print(OUT, OUT.stat().st_size)
