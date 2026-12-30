"""Lossless ELF symbol rows and address maps for the pinned FX30 FDAT catalog."""

import io
import re
import struct
import subprocess
from collections import namedtuple

SEC = namedtuple("Section", "no name kind flags va off size link info align entsize")
SYM = namedtuple("Symbol", "name info other shndx value size offset")


def sections_address(va, ranges):
    for start, size, off in ranges:
        if start <= va < start + size:
            return off + va - start
    return None


def demangle(names):
    unique = sorted({x for x in names if x.startswith("_Z") and re.fullmatch(r"[a-zA-Z0-9_.$]+", x)})
    result = {}
    if unique:
        lines = subprocess.run(
            ["c++filt", "-n"], input="\n".join(unique) + "\n", text=True, capture_output=True, check=True
        ).stdout.splitlines()
        result = dict(zip(unique, lines, strict=True))
    return [result.get(x, x) for x in names]


class Elf:
    def __init__(self, data):
        if len(data) < 64 or data[:7] != b"\x7fELF\x02\x01\x01":
            raise ValueError("not ELF64 LE")
        self.data = data
        self.kind, machine, _, self.entry, ph, sh, _, _, ps, pn, ss, sn, st = struct.unpack_from(
            "<HHIQQQI6H", data, 16
        )
        if machine != 183 or ss != 64 or not 0 < st < sn or sh + sn * ss > len(data):
            raise ValueError("not a sectioned AArch64 ELF")
        headers = list(struct.iter_unpack("<IIQQQQIIQQ", memoryview(data)[sh : sh + sn * ss]))
        self.sections = [SEC(i, self.string(headers[st][4] + s[0]), *s[1:]) for i, s in enumerate(headers)]
        self.byname = {s.name: s for s in self.sections}
        self.loads = []
        self.segments = []
        for i in range(pn):
            typ, flags, off, va, _, size, mem, _ = struct.unpack_from("<IIQQQQQQ", data, ph + i * ps)
            if typ == 1:
                self.loads.append((va, size, off))
                self.segments.append((i, flags, va, off, size, mem))
        self.symbols = {}
        self.relocs = []
        for s in self.sections:
            if s.kind != 8 and s.off + s.size > len(data):
                raise ValueError(f"truncated {s.name}")
            if s.kind in (2, 11):
                self.symbols[s.no] = list(self.read_symbols(s))
            elif s.kind == 4:
                self.relocs.append(s)
            elif s.kind == 9:
                raise ValueError("unexpected REL, expected RELA")

    def string(self, off):
        return self.data[off : self.data.index(b"\0", off)].decode("utf8", "backslashreplace")

    def offset(self, va):
        return sections_address(va, self.loads)

    def body(self, s):
        return memoryview(self.data)[s.off : s.off + s.size]

    def read_symbols(self, s):
        names = self.sections[s.link]
        for n, info, other, idx, value, size in struct.iter_unpack("<IBBHQQ", self.body(s)):
            offset = None
            if 0 < idx < len(self.sections) and (info & 15) != 6:
                target = self.sections[idx]
                delta = value if self.kind == 1 else value - target.va
                if target.kind != 8 and 0 <= delta < target.size:
                    offset = target.off + delta
            yield SYM(self.string(names.off + n), info, other, idx, value, size, offset)

    def relocation_rows(self, s):
        for i, (site, info, addend) in enumerate(struct.iter_unpack("<QQq", self.body(s))):
            off = self.sections[s.info].off + site if self.kind == 1 else self.offset(site)
            yield s.no, i, site, off, info & 0xFFFFFFFF, s.link, info >> 32, addend

    def versions(self):
        result = {}
        for s in self.sections:
            if s.name not in (".gnu.version_r", ".gnu.version_d"):
                continue
            strings = self.sections[s.link].off
            pos = s.off
            for _ in range(s.info):
                if s.name.endswith("_r"):
                    _, count, file, aux, step = struct.unpack_from("<HHIII", self.data, pos)
                    a = pos + aux
                    for _ in range(count):
                        _, _, idx, name, inc = struct.unpack_from("<IHHII", self.data, a)
                        result[idx & 32767] = self.string(strings + name), self.string(strings + file)
                        a += inc
                else:
                    _, _, idx, _, _, aux, step = struct.unpack_from("<HHHHIII", self.data, pos)
                    (name,) = struct.unpack_from("<I", self.data, pos + aux)
                    result[idx] = self.string(strings + name), None
                pos += step
        return result

    def store(self, db, obj):
        db.executemany(
            "INSERT INTO sections VALUES (?,?,?,?,?,?,?,?,?,?,?,?)", ((obj, *s) for s in self.sections)
        )
        db.executemany("INSERT INTO loads VALUES (?,?,?,?,?,?,?)", ((obj, *s) for s in self.segments))
        versions = self.versions()
        vs = self.byname.get(".gnu.version")
        for no, syms in self.symbols.items():
            section = self.sections[no]
            pretty = demangle([sym.name for sym in syms])

            def rows(syms=syms, no=no, section=section, pretty=pretty):
                for i, sym in enumerate(syms):
                    v = struct.unpack_from("<H", self.data, vs.off + 2 * i)[0] if vs and vs.link == no else 0
                    ver, need = versions.get(v & 32767, (None, None))
                    yield (
                        obj,
                        no,
                        i,
                        section.name,
                        sym.name,
                        pretty[i],
                        sym.info >> 4,
                        sym.info & 15,
                        sym.other,
                        sym.shndx,
                        hex(sym.value),
                        sym.size,
                        sym.offset,
                        v,
                        ver,
                        need,
                    )

            db.executemany("INSERT INTO symbols VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)", rows())
        for s in self.relocs:
            db.executemany(
                "INSERT INTO relocations VALUES (?,?,?,?,?,?,?,?,?)",
                ((obj, *r) for r in self.relocation_rows(s)),
            )
        dyn = self.byname.get(".dynamic")
        if dyn:
            for tag, val in struct.iter_unpack("<qQ", self.body(dyn)):
                if tag in (1, 14, 15, 29):
                    db.execute(
                        "INSERT INTO dynamic VALUES (?,?,?)",
                        (obj, tag, self.string(self.sections[dyn.link].off + val)),
                    )
        if ".debug_info" in self.byname:
            self.store_debug(db, obj)

    def store_debug(self, db, obj):
        from elftools.elf.elffile import ELFFile

        debug = ELFFile(io.BytesIO(self.data)).get_dwarf_info()
        for cu in debug.iter_CUs():
            lines = debug.line_program_for_CU(cu)

            def source(num, lines=lines):
                if not lines or not num or num > len(lines["file_entry"]):
                    return None
                file = lines["file_entry"][num - 1]
                prefix = lines["include_directory"][file.dir_index - 1] + b"/" if file.dir_index else b""
                return (prefix + file.name).decode("utf8", "backslashreplace")

            def dies(cu=cu, source=source):
                for die in cu.iter_DIEs():
                    attrs = die.attributes

                    def val(key, attrs=attrs):
                        a = attrs.get("DW_AT_" + key)
                        if a is None:
                            return None
                        return (
                            a.value.decode("utf8", "backslashreplace")
                            if isinstance(a.value, bytes)
                            else a.value
                        )

                    name, link, pc = (
                        val("name"),
                        val("linkage_name") or val("MIPS_linkage_name"),
                        val("low_pc"),
                    )
                    if name or link or pc is not None:
                        high = val("high_pc")
                        if (
                            pc is not None
                            and high is not None
                            and attrs["DW_AT_high_pc"].form != "DW_FORM_addr"
                        ):
                            high += pc
                        yield (
                            obj,
                            cu.cu_offset,
                            die.offset,
                            die.tag,
                            name,
                            link,
                            pc,
                            high,
                            source(val("decl_file")),
                            val("decl_line"),
                        )

            db.executemany("INSERT INTO dwarf_names VALUES (?,?,?,?,?,?,?,?,?,?)", dies())
            if lines:
                db.executemany(
                    "INSERT INTO dwarf_lines VALUES (?,?,?,?,?,?,?)",
                    (
                        (obj, cu.cu_offset, st.address, source(st.file), st.line, st.column, st.end_sequence)
                        for entry in lines.get_entries()
                        if (st := entry.state)
                    ),
                )
