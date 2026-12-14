# SPDX-License-Identifier: GPL-3.0-only
# Regenerate modules/menu/og4-data.h for FX30 6.01.  The encoder table is
# ogfile50p_fx30_v1 at native 6.01 addresses; it is a strict superset of the
# 25p ogfile2560_hs_s_fx30_v2 design.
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
OUT = Path(__file__).resolve().parent / "modules/menu/og4-data.h"


def stock(path):
    with ARCHIVE.open("rb") as f:
        b = subprocess.check_output(["cpio", "-i", "--quiet", "--to-stdout", "./" + path, path], stdin=f)
    print(path, len(b), hashlib.sha256(b).hexdigest())
    assert b
    return b


def header(path):
    b = path.read_bytes()
    print(path, len(b), hashlib.sha256(b).hexdigest())
    return b.decode()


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
src = header(HELPER / "expected_sites_ogsq_fx30_v2.h")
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

base_src = header(HELPER / "expected_mp_ogfile2560_hs_s_fx30_v2.h")
base_changes = {}
for sec in ["mp_av", "mp_lm"]:
    for a, n, kind, x, y in array(base_src, sec):
        if kind:
            base_changes[(sec, a)] = (n, bytes(x[:n]), bytes(y[:n]))

src50 = header(Path(__file__).resolve().parent / "expected_mp_ogfile50p_fx30_v1.h")
rows50 = {}
for sec in ["mp_av", "mp_lm"]:
    rows = []
    for a, n, kind, x, y in array(src50, sec):
        rows.append((a, n, kind, bytes(x[:n]), bytes(y[:n])))
        if kind:
            rows50[(sec, a)] = (n, bytes(x[:n]), bytes(y[:n]))
    rows50[sec] = rows

missing = [k for k in base_changes if k not in rows50]
mismatch = [k for k in base_changes if k in rows50 and rows50[k] != base_changes[k]]
assert not missing and not mismatch, (missing, mismatch)
print("50p encoder superset: base changes", len(base_changes), "50p changes", sum(1 for k in rows50 if isinstance(k, tuple)))

split = 0
for name, path in [("mp_av", av), ("mp_lm", lm)]:
    rows = rows50[name]
    print(name, len(rows), "rows", sum(1 for r in rows if r[2]), "changes")
    for a, n, kind, x, y in rows:
        assert 0 < n <= 16 and path[a:a + n] == x
        if name == "mp_av":
            assert 0x390000 <= a <= 0x3cf000 - n
        data += struct.pack("<IBB", a, n, kind) + x + (y if kind else b"")
    if name == "mp_av":
        split = len(data)

# Add the guarded NRT metadata patch and the two in-camera playback rows to
# the same libmpr transaction, exactly as the R7 playback build did.
used = set()
for a, n, kind, x, y in rows50["mp_lm"]:
    used.update(range(a, a + n))
for filename, play in [("nrt_xml_fx30_601_guarded.json", False), ("mp4_3x2_fx30_601.json", True)]:
    doc = json.loads((XMLROOT / filename).read_bytes())
    items = [r for r in doc["patches"] if not play or r["kind"].startswith("L4-play-")]
    guards = [r for r in doc["guards"] if not play or r["file_off"] in ("0x22234c", "0x22236c")]
    assert (len(items), len(guards)) == ((2, 2) if play else (14, 4))
    for r in guards + items:
        a = int(r["file_off"], 16)
        old = bytes.fromhex(r.get("old", r.get("bytes")))
        new = bytes.fromhex(r.get("new", ""))
        n = len(old)
        assert r["binary"] == "libmpr.so" and 0 < n <= 16 and old == lm[a:a + n]
        assert not new or (n == len(new) == 4 and a % 4 == 0)
        if a == 0 and not new and any(v[0] == 0 and v[1] == n and v[2] == 0 for v in rows50["mp_lm"]):
            continue
        assert not used.intersection(range(a, a + n)), hex(a)
        used.update(range(a, a + n))
        data += struct.pack("<IBB", a, n, int(bool(new))) + old + new
    print(filename, len(items), "changes", len(guards), "guards")

# pbmpr: xavcIfo_CommonMediaProfile::CompareResolution (libmpr 0x17febc).
# cset w0, eq -> cset w0, hs after cmp w1, #0x870 in the 3840x2160 case, so a
# 2560-row clip validates as 4K.  Part of the a6700 playback fix; harmless to
# stock clips because their heights are exact matches.
a = 0x17febc
old = bytes.fromhex("e0179f1a")
new = bytes.fromhex("e0379f1a")
assert lm[a:a + 4] == old, lm[a:a + 4].hex()
assert not used.intersection(range(a, a + 4))
used.update(range(a, a + 4))
data += struct.pack("<IBB", a, 4, 1) + old + new
print("pbmpr cmp_res playback row added")

# Back references: FF length distance_le16.  FF 00 escapes a literal FF.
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
    "/* Generated by gen-og4-data.py from FX30 L5 and the native 6.01 ogfile50p encoder design. */\n"
    f"enum {{ AP={start}, LM={split}, END={len(data)} }};\n"
    "static const unsigned char packed[]={" + ",".join(map(str, z)) + "};\n"
)
print(OUT, OUT.stat().st_size)
