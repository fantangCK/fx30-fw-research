"""Index all stock FX30 6.01 ELF objects, embedded images and the kernel, offline."""

import argparse
import hashlib
import json
import os
import re
import sqlite3
import struct
import subprocess
from pathlib import Path

from ap_symbols_elf import Elf
from ap_symbols_stage import FDAT, digest

APP = "72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883"
AV = "35a17d2db0131a1c2a83f29a11722b69924ea70eae801ff69d343cecddded8a3"
KERNEL = "6c47049aff99bac2fcab2f43566a5ea26321b153d7e123bdc414e43a773d184c"
CP = "2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247"
AV_BASE = 0xFFFFFFC001000000
SCHEMA = """
CREATE TABLE files(path TEXT PRIMARY KEY, kind, bytes, sha256, obj, symlink, parent_offset);
CREATE TABLE objects(obj INTEGER PRIMARY KEY, path UNIQUE, sha256 UNIQUE, bytes, format, entry_va, base_va);
CREATE TABLE sections(obj, no, name, kind, flags, va, off, size, link, info, align, entsize, PRIMARY KEY(obj,no));
CREATE TABLE loads(obj, no, flags, va, off, filesz, memsz);
CREATE TABLE symbols(obj, tab, idx, table_name, name, demangled, binding, type, other, shndx, value_hex, size, off, version_id, version, provider, PRIMARY KEY(obj,tab,idx));
CREATE TABLE relocations(obj, section, idx, site, off, type, symtab, symidx, addend);
CREATE TABLE dynamic(obj, tag, name);
CREATE TABLE dwarf_names(obj, cu, die, tag, name, linkage, low_pc, high_pc, file, line);
CREATE TABLE dwarf_lines(obj, cu, va, file, line, col, end_sequence);
CREATE TABLE kernel_symbols(obj, idx, kind, name, relative, va_hex, off, name_off);
CREATE TABLE model_settings(obj, id INTEGER PRIMARY KEY, name, kind, cell_va, width);
CREATE TABLE readelf_checks(obj, table_name, num, check_kind);
CREATE VIEW elf_symbols AS SELECT o.path,s.*,h.name AS section, CASE WHEN shndx=0 THEN 'UND' WHEN shndx=65521 THEN 'ABS' ELSE 'defined' END AS state FROM symbols s JOIN objects o USING(obj) LEFT JOIN sections h ON s.obj=h.obj AND s.shndx=h.no;
"""


def kernel_symbols(data):
    if hashlib.sha256(data).hexdigest() != KERNEL:
        raise ValueError("unknown kernel")
    (count,) = struct.unpack_from("<Q", data, 0x4AAB00)
    (base,) = struct.unpack_from("<Q", data, 0x4AAA00)
    pos = 0x4AAC00
    tokens = []
    for t in struct.unpack_from("<256H", data, 0x522700):
        start = 0x522300 + t
        tokens.append(data[start : data.index(0, start, 0x522700)])
    rows = []
    last = 0
    for idx, delta in enumerate(struct.unpack_from(f"<{count}I", data, 0x482500)):
        if (
            idx % 256 == 0
            and struct.unpack_from("<Q", data, 0x521D00 + 8 * (idx // 256))[0] != pos - 0x4AAC00
        ):
            raise ValueError("kallsyms marker mismatch")
        n = data[pos]
        text = b"".join(tokens[i] for i in data[pos + 1 : pos + 1 + n]).decode("ascii")
        if delta < last or len(text) < 2:
            raise ValueError("invalid kallsyms row")
        rows.append(
            (idx, text[0], text[1:], delta, hex(base + delta), delta if delta < len(data) else None, pos)
        )
        pos += n + 1
        last = delta
    if pos != 0x521C25 or rows[1][2] != "_text" or rows[-1][2] != "_end":
        raise ValueError("invalid kallsyms boundaries")
    return rows


def embedded(data):
    for m in re.finditer(rb"\x7fELF\x02\x01\x01", data):
        start = m.start()
        if not start or start + 64 > len(data) or data[start + 18 : start + 20] != b"\xb7\0":
            continue
        (sh,) = struct.unpack_from("<Q", data, start + 40)
        size, num = struct.unpack_from("<HH", data, start + 58)
        if size == 64 and num and 64 <= sh < len(data) - start and sh + size * num <= len(data) - start:
            yield start, data[start : start + sh + size * num]


def check_readelf(db, obj, elf, path, data):
    # Independent binutils count check, including symbol zero and versioned aliases.
    if path is None:
        fd = os.memfd_create("nested-elf")
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            return check_readelf(db, obj, elf, f"/proc/{os.getpid()}/fd/{fd}", data)
    txt = subprocess.check_output(["readelf", "-Ws", path], env={**os.environ, "LC_ALL": "C"})
    counts = {k.decode(): int(v) for k, v in re.findall(rb"Symbol table '([^']+)' contains (\d+) entr", txt)}
    expected = {elf.sections[no].name: len(s) for no, s in elf.symbols.items()}
    if counts != expected:
        raise ValueError((path, counts, expected))
    db.executemany(
        "INSERT INTO readelf_checks VALUES (?,?,?,?)", ((obj, k, v, "readelf -Ws") for k, v in counts.items())
    )


def build(raw, out):
    from photo_ap_static import BIAS, NAMES, audit

    info = json.loads((raw / "source.json").read_text())
    if info["fdat_sha256"] != FDAT:
        raise ValueError("wrong source")
    for name, h in [
        ("usr/lib/appFw.so", APP),
        ("system/av-cam.bin", AV),
        ("system/vmlinux.bin", KERNEL),
        ("cp/cpapp-b.bin", CP),
    ]:
        if digest(raw / name) != h:
            raise ValueError("wrong image: " + name)
    out.mkdir()
    (out / "source.json").write_bytes((raw / "source.json").read_bytes())
    db = sqlite3.connect(out / "symbols.sqlite3")
    db.executescript("PRAGMA journal_mode=OFF; PRAGMA synchronous=OFF; PRAGMA cache_size=-131072;" + SCHEMA)
    seen = {}

    def add(path, data, nested=None):
        h = hashlib.sha256(data).hexdigest()
        fmt = {AV: "av-cam", KERNEL: "kernel", CP: "cp"}.get(h)
        elf = None
        if data.startswith(b"\x7fELF"):
            elf = Elf(data)
            fmt = {1: "REL", 2: "EXEC", 3: "DYN"}[elf.kind]
        obj = seen.get(h)
        if fmt and obj is None:
            obj = seen[h] = len(seen) + 1
            if obj % 50 == 0 or h in (APP, AV, CP, KERNEL):
                print(obj, path, flush=True)
            base = {AV: hex(AV_BASE), KERNEL: "0xffffff8008080000", CP: "0x108000"}.get(h)
            db.execute(
                "INSERT INTO objects VALUES (?,?,?,?,?,?,?)",
                (obj, path, h, len(data), fmt, hex(elf.entry) if elf else None, base),
            )
            if elf:
                check_readelf(db, obj, elf, raw / path if nested is None else None, data)
                elf.store(db, obj)
            if h == KERNEL:
                db.executemany(
                    "INSERT INTO kernel_symbols VALUES (?,?,?,?,?,?,?,?)",
                    ((obj, *r) for r in kernel_symbols(data)),
                )
            if h == APP:
                for key, (name, cell) in audit(data).items():
                    (kind,) = struct.unpack_from("<I", data, NAMES - BIAS + 24 * key)
                    db.execute(
                        "INSERT INTO model_settings VALUES (?,?,?,?,?,?)",
                        (obj, key, name, kind, *(cell or (None, None))),
                    )
        db.execute(
            "INSERT INTO files VALUES (?,?,?,?,?,?,?)",
            (path, fmt or "asset", len(data), h, obj, None, nested),
        )

    for folder in ["usr", "root", "system", "cp", "initrd", "updater", "nor", "payload"]:
        for file in sorted((raw / folder).rglob("*")):
            name = file.relative_to(raw).as_posix()
            if file.is_symlink():
                db.execute(
                    "INSERT INTO files VALUES (?,?,NULL,NULL,NULL,?,NULL)",
                    (name, "symlink", os.readlink(file)),
                )
            elif file.is_file():
                if name.startswith("payload/0700_part_image/dev/") or name == "system/initrd.img":
                    db.execute(
                        "INSERT INTO files VALUES (?,?,?,?,NULL,NULL,NULL)",
                        (name, "container", file.stat().st_size, digest(file)),
                    )
                    continue
                data = file.read_bytes()
                add(name, data)
                for off, blob in embedded(data):
                    add(f"{name}@{off:#x}", blob, off)
    db.executescript("""CREATE INDEX by_name ON symbols(name);
        CREATE INDEX by_address ON symbols(obj,off);
        CREATE INDEX by_site ON relocations(obj,off);
        CREATE INDEX kernel_name ON kernel_symbols(name);
        CREATE INDEX debug_pc ON dwarf_names(obj,low_pc);
        CREATE INDEX debug_line ON dwarf_lines(obj,va);""")
    print(db.execute("SELECT format,count(*) FROM objects GROUP BY format").fetchall())
    db.close()


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("out", type=Path)
    build(**vars(cli.parse_args()))
