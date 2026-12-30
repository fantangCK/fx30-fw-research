"""Recover structural and candidate symbol evidence in stock FX30 AP and MP images.

All coordinates named *_off are object-local file offsets, not process addresses.
Never executes input code. See ap_symbols_stage.py and ap_symbols_catalog.py first.
"""

import argparse
import hashlib
import json
import re
import shutil
import sqlite3
import struct
from bisect import bisect_right
from collections import defaultdict
from pathlib import Path

from ap_symbols_catalog import AV_BASE, CP, kernel_symbols
from ap_symbols_elf import Elf, demangle
from ap_symbols_stage import digest

SCHEMA = """
CREATE TABLE function_index(obj, off, sources, exact_names, PRIMARY KEY(obj,off)) WITHOUT ROWID;
CREATE TABLE calls_xrefs(obj, site_off, target_off, symbol, method, nearest_entry_off);
CREATE TABLE literals(obj, off, kind, text);
CREATE TABLE string_xrefs(obj, site_off, second_off, string_off, method, nearest_entry_off);
CREATE TABLE names_candidates(obj, entry_off, site_off, string_off, kind, candidate, evidence);
CREATE TABLE pointers(obj, site_off, target_off, kind);
CREATE TABLE rtti_types(obj, type_off, kind, name_off, raw_name, name);
CREATE TABLE rtti_bases(obj, type_off, ordinal, base_off, external_symbol, offset_flags);
CREATE TABLE rtti_vtables(obj, type_off, address_point_off, offset_to_top, slot_count);
CREATE TABLE ambiguous_runs(obj, address_point_off, first_omitted_off, omitted, reason);
CREATE TABLE rtti_slots(obj, type_off, address_point_off, idx, slot_off, target_off, symbol);
CREATE TABLE plt(obj, stub_off, got_off, name);
CREATE TABLE unwind(obj, entry_off, fde_off);
CREATE TABLE asset_scan(path, off, text);
"""
AV_META = {0x38AA18: "class", 0x38AD70: "si", 0x38AAB0: "vmi"}
META = {
    "_ZTVN10__cxxabiv117__class_type_infoE": "class",
    "_ZTVN10__cxxabiv120__si_class_type_infoE": "si",
    "_ZTVN10__cxxabiv121__vmi_class_type_infoE": "vmi",
}


def meta_kind(name):
    return META.get(name)


def signed(x, bits):
    return x - ((x >> (bits - 1)) << bits)


def page(pc, w):
    return (pc & ~4095) + (signed(((w >> 29) & 3) | ((w >> 3) & 0x1FFFFC), 21) << 12)


def branch(pc, w):
    if w >> 26 == 0x25:
        return pc + 4 * signed(w & 0x3FFFFFF, 26)
    return None


def slots(point, ptr, imported, headers, code, data=b""):
    # Pairs of null destructor slots occur in abstract bases. Require a following pure virtual.
    pos = point
    while pos not in headers:
        target, sym = ptr.get(pos), imported.get(pos)
        if target is not None and code(target):
            yield pos, target, sym
        elif sym and (sym.startswith(("_Z", "__cxa_"))) and not sym.startswith(("_ZTI", "_ZTV", "_ZTS")):
            yield pos, None, sym
        elif (
            pos < point + 16
            and data[point : point + 16] == bytes(16)
            and imported.get(point + 16) == "__cxa_pure_virtual"
            and not any(p in headers or p in ptr or p in imported for p in (point, point + 8))
        ):
            yield pos, None, None
        else:
            break
        pos += 8


def table(db, name, obj, rows):
    n = len(db.execute(f"PRAGMA table_info({name})").fetchall())
    db.executemany(f"INSERT INTO {name} VALUES ({','.join('?' * n)})", ((obj, *row) for row in rows))


PRINTABLE = re.compile(rb"[\t\n\r -~]{4,}\x00")
SOURCE = re.compile(r"[\w./+\-]+\.(?:cpp|cxx|cc|c|hpp|h|S)\Z")
QUALIFIED = re.compile(r"(?<![\w:])(?:[A-Za-z_]\w*::)+~?[A-Za-z_]\w*")
IDENT = re.compile(r"[a-zA-Z_]\w{3,}\Z")


def classify(text):
    if SOURCE.fullmatch(text):
        return "source"
    if QUALIFIED.search(text):
        return "qualified"
    if IDENT.fullmatch(text):
        return "identifier"
    return "literal"


class Image:
    def __init__(self, db, obj, fmt, data):
        self.db, self.obj, self.fmt, self.data = db, obj, fmt, data
        self.ptr, self.ext, self.meta = {}, {}, {}
        self.starts, self.names = defaultdict(set), defaultdict(set)
        self.strings, self.call_reloc = {}, {}
        self.elf = None
        if fmt == "av-cam":
            self.code_ranges = [(0x58, 0x30A1A4)]
            self.text_ranges = [(0x30A1A8, len(data))]
            for m in re.finditer(b"\xc0\xff\xff\xff", data):
                pos = m.start() - 4
                if pos >= 0 and pos % 8 == 0:
                    target = struct.unpack_from("<Q", data, pos)[0] - AV_BASE
                    if 0 <= target < len(data):
                        self.ptr[pos] = target
            self.meta = {p: AV_META[v] for p, v in self.ptr.items() if v in AV_META and p >= 0x30A1A8}
        elif fmt == "kernel":
            self.code_ranges = [(0, 0x430000), (0x5B0000, 0x5D8190)]
            self.text_ranges = [(0x430000, 0x5B0000), (0x5D8190, len(data))]
            for _, kind, name, _, _, off, _ in kernel_symbols(data):
                if kind in "TtW" and self.code(off):
                    self.entry(off, "kallsyms", name)
        else:
            e = self.elf = Elf(data)
            self.code_ranges = [
                (s.off, s.off + s.size) for s in e.sections if s.flags & 4 and s.kind == 1 and s.size
            ]
            self.text_ranges = [
                (s.off, s.off + s.size)
                for s in e.sections
                if s.kind == 1
                and s.flags & 2
                and not s.flags & 4
                and not s.name.startswith((".eh_frame", ".gcc_except_table"))
            ]
            self.elf_evidence()

    def code(self, off):
        if off is None or off & 3:
            return False
        return any(start <= off < end for start, end in self.code_ranges)

    def entry(self, off, source, name=None):
        if self.code(off):
            self.starts[off].add(source)
            if name:
                self.names[off].add(name)

    def elf_evidence(self):
        e = self.elf
        local_meta = {}
        if e.entry:
            self.entry(e.offset(e.entry), "elf_entry")
        for syms in e.symbols.values():
            for sym in syms:
                if sym.info & 15 in (2, 10):
                    self.entry(sym.offset, "symbol", sym.name)
                if sym.offset is not None and meta_kind(sym.name):
                    local_meta[sym.offset + 16] = meta_kind(sym.name)
        for s in e.sections:
            if s.name in (".init", ".fini"):
                self.entry(s.off, s.name)
        for pc, name in self.db.execute(
            "SELECT low_pc,coalesce(linkage,name) FROM dwarf_names WHERE obj=? AND low_pc>0 AND tag='DW_TAG_subprogram'",
            (self.obj,),
        ):
            self.entry(e.offset(pc), "dwarf", name)
        for sec in e.relocs:
            for _, _, _, site, typ, tab, idx, a in e.relocation_rows(sec):
                if site is None:
                    continue
                sym = e.symbols[tab][idx]
                target = None
                if typ == 1027:
                    target = e.offset(a)
                elif typ == 257:
                    if sym.offset is not None:
                        if e.kind == 1:
                            s = e.sections[sym.shndx]
                            if 0 <= sym.value + a < s.size:
                                target = sym.offset + a
                        else:
                            target = e.offset(sym.value + a)
                    if sym.name:
                        self.ext[site] = sym.name
                    if meta_kind(sym.name) and a == 16:
                        self.meta[site] = meta_kind(sym.name)
                elif typ == 1026:
                    self.ext[site] = sym.name
                elif typ == 283:
                    dest = None if sym.offset is None else sym.offset + a
                    self.call_reloc[site] = (dest if self.code(dest) else None, sym.name)
                if target is not None:
                    self.ptr[site] = target
        # Non-PIE executables store link-time absolute references without RELA.
        if e.kind == 2:
            for s in e.sections:
                if s.kind not in (1, 14, 15) or not s.flags & 2 or s.flags & 4:
                    continue
                for off in range((s.off + 7) & ~7, s.off + s.size - 7, 8):
                    (value,) = struct.unpack_from("<Q", self.data, off)
                    target = e.offset(value) if value else None
                    if target is not None and off not in self.ext:
                        self.ptr.setdefault(off, target)
        if local_meta:
            self.meta.update((p, local_meta[v]) for p, v in self.ptr.items() if v in local_meta)
        hdr = e.byname.get(".eh_frame_hdr")
        if hdr:
            if self.data[hdr.off : hdr.off + 4] != b"\x01\x1b\x03\x3b":
                raise ValueError("unexpected unwind format")
            (count,) = struct.unpack_from("<I", self.data, hdr.off + 8)
            if hdr.size != 12 + 8 * count:
                raise ValueError("truncated unwind index")
            for delta, fde in struct.iter_unpack("<ii", e.body(hdr)[12:]):
                off, record = e.offset(hdr.va + delta), e.offset(hdr.va + fde)
                self.db.execute("INSERT INTO unwind VALUES (?,?,?)", (self.obj, off, record))
                self.entry(off, "unwind")
        plt = e.byname.get(".plt")
        if plt:
            # Some objects append a 32-byte TLS resolver after the JUMP_SLOT stubs.
            stubs = sum(row[4] == 1026 for row in e.relocation_rows(e.byname[".rela.plt"]))
            if plt.size - 32 - 16 * stubs not in (0, 32):
                raise ValueError(f"unexpected PLT length {self.obj}")
            for pos in range(32, 32 + 16 * stubs, 16):
                off = plt.off + pos
                a, b, c, d = struct.unpack_from("<4I", self.data, off)
                if (a & 0x9F00001F, b & 0xFFC003FF, c & 0xFFC003FF, d) != (
                    0x90000010,
                    0xF9400211,
                    0x91000210,
                    0xD61F0220,
                ):
                    raise ValueError(f"unknown PLT {self.obj}:{off:x}")
                disp = ((b >> 10) & 4095) * 8
                got = e.offset(page(plt.va + pos, a) + disp)
                if disp != (c >> 10) & 4095 or got not in self.ext:
                    raise ValueError(f"PLT/GOT mismatch {self.obj}:{off:x}")
                self.db.execute("INSERT INTO plt VALUES (?,?,?,?)", (self.obj, off, got, self.ext[got]))
                self.entry(off, "plt")

    def rtti(self):
        types = {}
        for site, kind in self.meta.items():
            name = self.ptr.get(site + 8)
            if name is None:
                continue
            end = self.data.find(b"\0", name)
            if end <= name or not re.fullmatch(rb"\*?[\w.$]+", self.data[name:end]):
                continue
            types[site] = (kind, name, self.data[name:end].decode("ascii"))
        pretty = demangle(["_ZTS" + t[2].lstrip("*") for t in types.values()])
        labels = dict(zip(types, pretty, strict=True))
        for (site, (kind, name, raw)), decoded in zip(types.items(), pretty, strict=True):
            self.db.execute(
                "INSERT INTO rtti_types VALUES (?,?,?,?,?,?)",
                (self.obj, site, kind, name, raw, decoded.removeprefix("typeinfo name for ")),
            )
            if kind == "class":
                continue
            n = 1 if kind == "si" else struct.unpack_from("<I", self.data, site + 20)[0]
            if n > 1024:
                raise ValueError(f"invalid base count at {site:x}")
            for i in range(n):
                pos = site + 16 if kind == "si" else site + 24 + 16 * i
                flags = None if kind == "si" else struct.unpack_from("<q", self.data, pos + 8)[0]
                self.db.execute(
                    "INSERT INTO rtti_bases VALUES (?,?,?,?,?,?)",
                    (self.obj, site, i, self.ptr.get(pos), self.ext.get(pos), flags),
                )
        candidates = {}
        for site, typ in self.ptr.items():
            if typ not in types or site < 8 or site - 8 in self.ptr or site - 8 in self.ext:
                continue
            delta = struct.unpack_from("<q", self.data, site - 8)[0]
            if -0x1000000 <= delta <= 0:
                candidates[site - 8] = (typ, delta)
        for header, (typ, delta) in candidates.items():
            point = header + 16
            rows = list(slots(point, self.ptr, self.ext, candidates, self.code, self.data))
            # MP state-machine dispatch arrays abut vtables with no separator.
            # Keep all raw pointers, but do not attribute unbounded tails to the type.
            if self.fmt == "av-cam":
                event = "::process_event_functor" in labels[typ]
                limit = 4 if event else 64
                if len(rows) > limit:
                    reason = "event_family_4" if event else "unresolved_run_cap_64"
                    self.db.execute(
                        "INSERT INTO ambiguous_runs VALUES (?,?,?,?,?)",
                        (self.obj, point, rows[limit][0], len(rows) - limit, reason),
                    )
                    rows = rows[:limit]
            if not rows:
                continue
            self.db.execute(
                "INSERT INTO rtti_vtables VALUES (?,?,?,?,?)", (self.obj, typ, point, delta, len(rows))
            )
            for i, (site, target, sym) in enumerate(rows):
                self.db.execute(
                    "INSERT INTO rtti_slots VALUES (?,?,?,?,?,?,?)",
                    (self.obj, typ, point, i, site, target, sym),
                )
                self.entry(target, "virtual")

    def analyze(self):
        for start, end in self.text_ranges:
            for m in PRINTABLE.finditer(self.data, start, end):
                t = m[0][:-1].decode("ascii")
                self.strings[m.start()] = (classify(t), t)
        table(self.db, "literals", self.obj, ((off, *v) for off, v in self.strings.items()))
        self.rtti()
        refs, calls, pointers = [], [], []
        for site, target in self.ptr.items():
            if self.code(target):
                self.entry(target, "pointer")
                pointers.append((site, target, "code"))
            elif target in self.strings:
                pointers.append((site, target, "string"))
                refs.append((site, None, target, "data_pointer"))
        table(self.db, "pointers", self.obj, pointers)
        for start, end in self.code_ranges:
            words = memoryview(self.data)[start : end - (end - start) % 4].cast("I")
            # Each PC-relative reference stays within a single code section for ET_REL.
            sec_va = start
            if self.elf and self.fmt != "REL":
                sec_va = next(s.va for s in self.elf.sections if s.off == start and s.flags & 4)
            for i, w in enumerate(words):
                site = start + 4 * i
                if w >> 26 == 0x25:
                    if site in self.call_reloc:
                        dest, sym = self.call_reloc[site]
                        calls.append((site, dest, sym, "CALL26"))
                    else:
                        va = branch(sec_va + 4 * i, w)
                        if self.fmt == "REL" and not start <= va < end:
                            continue
                        dest = self.elf.offset(va) if self.elf and self.fmt != "REL" else va
                        if not self.code(dest):
                            continue
                        calls.append((site, dest, None, "BL"))
                    self.entry(dest, "call")
                elif w & 0xFFC07FFF == 0xA9807BFD and w & 0x200000:
                    self.entry(site, "frame_candidate")
                elif self.fmt != "REL" and (w & 0x1F000000) == 0x10000000:
                    pc = sec_va + 4 * i
                    if w >> 31 == 0:
                        va = pc + signed(((w >> 29) & 3) | ((w >> 3) & 0x1FFFFC), 21)
                        dest = self.elf.offset(va) if self.elf else va
                        if dest in self.strings:
                            refs.append((site, None, dest, "adr"))
                        continue
                    reg, base = w & 31, page(pc, w)
                    for j in range(i + 1, min(i + 7, len(words))):
                        ins = words[j]
                        if ins >> 26 in (0x25, 5) or ins & 0xFFFFFC1F in (0xD61F0000, 0xD65F0000, 0xD63F0000):
                            break
                        if ((ins >> 5) & 31) == reg and (ins & 0xFFC00000) in (0x91000000, 0xF9400000):
                            load = ins >> 24 == 0xF9
                            va = base + ((ins >> 10) & 4095) * (8 if load else 1)
                            dest = self.elf.offset(va) if self.elf else va
                            if load:
                                dest = self.ptr.get(dest)
                            if dest in self.strings:
                                refs.append((site, start + 4 * j, dest, "adrp_ldr" if load else "adrp_add"))
                        if ins & 31 == reg:
                            break
        if self.fmt == "REL":
            for sec in self.elf.relocs:
                for _, _, _, site, typ, tab, idx, a in self.elf.relocation_rows(sec):
                    sym = self.elf.symbols[tab][idx]
                    if typ in (275, 277, 261) and sym.offset is not None and sym.offset + a in self.strings:
                        refs.append((site, None, sym.offset + a, "rela_" + str(typ)))
        # Keep frame-only sites searchable, but do not split a short guarded
        # function prologue (e.g. sequence_touch_tracking::run) at its stack save.
        starts = []
        for off in sorted(self.starts):
            if (
                self.starts[off] == {"frame_candidate"}
                and starts
                and off - starts[-1] <= 32
                and self.starts[starts[-1]] != {"frame_candidate"}
            ):
                prev = memoryview(self.data)[starts[-1] : off].cast("I")
                if not any(w >> 26 == 5 or w & 0xFFFFFC1F in (0xD65F0000, 0xD61F0000) for w in prev):
                    continue
            starts.append(off)

        def nearest(off):
            idx = bisect_right(starts, off)
            if (
                idx
                and off - starts[idx - 1] < 4096
                and any(lo <= starts[idx - 1] <= off < hi for lo, hi in self.code_ranges)
            ):
                return starts[idx - 1]
            return None

        table(
            self.db,
            "function_index",
            self.obj,
            (
                (off, ",".join(sorted(self.starts[off])), ",".join(sorted(self.names.get(off, ()))))
                for off in sorted(self.starts)
            ),
        )
        table(self.db, "calls_xrefs", self.obj, ((*row, nearest(row[0])) for row in calls))

        def xrefs():
            for site, second, target, method in refs:
                entry = None if method == "data_pointer" else nearest(site)
                kind, text = self.strings[target]
                if entry is not None and kind in ("source", "qualified", "identifier"):
                    candidate = QUALIFIED.search(text)[0] if kind == "qualified" else text
                    self.db.execute(
                        "INSERT INTO names_candidates VALUES (?,?,?,?,?,?,?)",
                        (self.obj, entry, site, target, kind, candidate, method),
                    )
                yield site, second, target, method, entry

        table(self.db, "string_xrefs", self.obj, xrefs())


def load(raw, path):
    file, _, inner = path.partition("@0x")
    data = (raw / file).read_bytes()
    if inner:
        from ap_symbols_catalog import embedded

        return dict(embedded(data))[int(inner, 16)]
    return data


def build(raw, catalog, cp, out):
    report = json.loads((cp / "manifest.json").read_text())
    if report["image"]["sha256"] != CP or report["sha256"]["symbols.sqlite3"] != digest(
        cp / "symbols.sqlite3"
    ):
        raise ValueError("expected stock CP catalog")
    out.mkdir()
    for file in ("symbols.sqlite3", "source.json"):
        shutil.copyfile(catalog / file, out / file)
    db = sqlite3.connect(out / "symbols.sqlite3")
    db.executescript("PRAGMA journal_mode=OFF; PRAGMA synchronous=OFF; PRAGMA cache_size=-196608;" + SCHEMA)
    for obj, path, fmt, sha in db.execute("SELECT obj,path,format,sha256 FROM objects ORDER BY obj"):
        if obj % 50 == 0 or obj in (160, 556, 557):
            print(obj, path, flush=True)
        data = load(raw, path)
        if hashlib.sha256(data).hexdigest() != sha:
            raise ValueError("input changed: " + path)
        if fmt == "cp":
            db.execute("ATTACH DATABASE ? AS cp", ((cp / "symbols.sqlite3").resolve().as_uri() + "?mode=ro",))
            for name in report["rows"]:
                if not re.fullmatch("[a-z_]+", name):
                    raise ValueError(name)
                db.execute(f"CREATE TABLE cp_{name} AS SELECT * FROM cp.{name}")
            table(
                db,
                "function_index",
                obj,
                (
                    (int(va, 16) - 0x108000, "cp:" + isa + ":" + src, "")
                    for va, isa, src in db.execute("SELECT va,isa,sources FROM cp_function_index")
                ),
            )
        else:
            Image(db, obj, fmt, data).analyze()
    for (path,) in db.execute(
        "SELECT path FROM files WHERE kind='asset' AND (path LIKE '%.bin' OR path LIKE '%.tlv' OR path LIKE '%.dat' OR path LIKE 'usr/lib/%')"
    ):
        data = (raw / path).read_bytes()
        db.executemany(
            "INSERT INTO asset_scan VALUES (?,?,?)",
            ((path, m.start(), m[0][:-1].decode("ascii")) for m in PRINTABLE.finditer(data)),
        )
    db.commit()
    db.close()


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for arg in ("raw", "catalog", "cp", "out"):
        cli.add_argument(arg, type=Path)
    build(**vars(cli.parse_args()))
