#!/usr/bin/env python3
"""Build the ADC14 helper libraries (Windows-native, zig cc; no WSL needed).

Four libraries, all freestanding AArch64 shared objects in the kit's libJit.so
shape, linked against the FX30 6.01 libsencore.so for the three imports
(dmm_alloc/dmm_free/sen_dma_transfer) and nothing else:

  libJit_adc14_check.so   read-only state checker (adc14_check.c)
  libJit_adc14_a000.so    readcheck.c LEVEL=16, expected_words_adc14a000_fx30_v1.h  (force ADC14 candidate)
  libJit_adc14_a100.so    readcheck.c LEVEL=16, expected_words_adc12a100_fx30_v1.h  (force ADC12 control)
  libJit_adc14_stock.so   readcheck.c LEVEL=16, expected_words_adc14stock_fx30_v1.h (restore)

Same compiler flags as the kit's build_fx30_write.sh. Run gen_adc14.py first.

  python tools/adc14/build_adc14.py
"""
import hashlib
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
KIT = ROOT / "reference" / "fx30-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
HELPER = KIT / "helper"
HELPER_FX30 = KIT / "helper_fx30"
GEN = HERE / "gen"
READCHECK = HELPER / "readcheck.c"
FX30READ = HELPER_FX30 / "fx30read.c"

SEN_CANDIDATES = [
    ROOT / "qemu" / "output" / "dbg15" / "lib" / "libsencore.so",
    ROOT / "qemu" / "output" / "shimtest" / "libsencore.so",
]

WRITE_LIBS = [
    ("a000", "expected_words_adc14a000_fx30_v1.h"),
    ("a100", "expected_words_adc12a100_fx30_v1.h"),
    ("stock", "expected_words_adc14stock_fx30_v1.h"),
]

FLAGS = [
    "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
    "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now",
    "-g0", "-s", "-Wl,-z,max-page-size=4096",
]


def zig_cc():
    return [sys.executable, "-m", "ziglang", "cc"]


def find_sen():
    import os
    env = os.environ.get("FX30_LIBSENCORE")
    for p in ([Path(env)] if env else []) + SEN_CANDIDATES:
        if p.is_file():
            return p
    raise SystemExit("libsencore.so not found; set FX30_LIBSENCORE (see build_adc14.py SEN_CANDIDATES)")


def run(cmd):
    print("+", " ".join(str(c) for c in cmd[:3]), "...")
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if r.returncode:
        print(r.stdout[-3000:])
        print(r.stderr[-3000:])
        raise SystemExit(f"compile failed: {cmd[-1]}")
    return r


def main():
    for f in WRITE_LIBS:
        if not (GEN / f[1]).is_file():
            raise SystemExit(f"{GEN / f[1]} missing; run python tools/adc14/gen_adc14.py first")
    if not READCHECK.is_file() or not FX30READ.is_file():
        raise SystemExit("kit helper sources missing (reference/fx30-open-gate-test incomplete)")
    sen = find_sen()
    print(f"libsencore: {sen}")
    cc = zig_cc()
    pins = {}

    for tag, header in WRITE_LIBS:
        out = HERE / f"libJit_adc14_{tag}.so"
        run(cc + FLAGS + [
            "-DLEVEL=16", f'-DWORDS_H="{header}"',
            f"-I{GEN}", f"-I{HELPER}",
            str(READCHECK), str(sen), "-o", str(out),
        ])
        pins[tag] = (hashlib.sha256(out.read_bytes()).hexdigest(), out.stat().st_size)

    out = HERE / "libJit_adc14_check.so"
    run(cc + FLAGS + [
        "-Wno-unused-function", "-Wno-unused-const-variable", "-Wno-unused-variable",
        "-DDUMP=0",
        f"-I{HELPER}", f"-I{HELPER_FX30}", f"-I{GEN}",
        str(HERE / "adc14_check.c"), str(sen), "-o", str(out),
    ])
    pins["check"] = (hashlib.sha256(out.read_bytes()).hexdigest(), out.stat().st_size)

    print()
    for tag, (sha, size) in sorted(pins.items()):
        print(f"{sha} {size} adc14_{tag}")
    import json
    (HERE / "pins.json").write_text(json.dumps({k: list(v) for k, v in sorted(pins.items())}, indent=1) + "\n", encoding="utf8")
    print("pins.json written")


if __name__ == "__main__":
    sys.exit(main())
