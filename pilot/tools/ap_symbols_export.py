"""Validate and export a fresh private FX30 catalog. Non-ELF addresses retain their own domains."""

import argparse
import csv
import json
import shutil
import sqlite3
import struct
from pathlib import Path

from ap_symbols import load
from ap_symbols_stage import digest

SQL = """
CREATE INDEX call_target ON calls_xrefs(obj,target_off);
CREATE INDEX call_site ON calls_xrefs(obj,site_off);
CREATE INDEX call_origin ON calls_xrefs(obj,nearest_entry_off);
CREATE INDEX lit_off ON literals(obj,off);
CREATE INDEX string_target ON string_xrefs(obj,string_off);
CREATE INDEX name_entry ON names_candidates(obj,entry_off);
CREATE INDEX candidate ON names_candidates(candidate);
CREATE INDEX ptr_target ON pointers(obj,target_off);
CREATE INDEX type_address ON rtti_types(obj,type_off);
CREATE INDEX type_name ON rtti_types(name);
CREATE INDEX vt_class ON rtti_vtables(obj,type_off);
CREATE INDEX slot_target ON rtti_slots(obj,target_off);
CREATE INDEX slot_class ON rtti_slots(obj,type_off);
CREATE INDEX plt_stub ON plt(obj,stub_off);
CREATE INDEX cp_addr ON cp_function_index(va,isa);
CREATE INDEX cp_target ON cp_calls_xrefs(target_va);
CREATE INDEX cp_virtual ON cp_rtti_slots(function_va);
CREATE INDEX debug_name ON dwarf_names(name);
CREATE INDEX reloc_symbol ON relocations(obj,symtab,symidx);
CREATE INDEX symbol_pretty ON symbols(demangled);
CREATE VIEW virtual_methods AS SELECT o.path, r.obj, t.name AS class_name, r.type_off, r.address_point_off,
 r.idx, r.slot_off, r.target_off, r.symbol FROM rtti_slots r JOIN rtti_types t USING(obj,type_off) JOIN objects o USING(obj);
CREATE VIEW function_map AS SELECT o.path,o.format,f.obj,printf('0x%x',f.off) AS file_offset,
 CASE WHEN o.format='REL' THEN NULL WHEN o.format='cp' THEN printf('0x%08x',f.off+0x108000)
 WHEN o.format='av-cam' THEN printf('0x%016x',f.off+0xffffffc001000000)
 WHEN o.format='kernel' THEN printf('0x%016x',f.off+0xffffff8008080000)
 ELSE printf('0x%x',s.va+f.off-s.off) END AS image_va,
 f.sources, f.exact_names, g.named_stub, n.qualified_candidates, coalesce(v.class_candidates,cp.virtual_classes) AS class_candidates,
 cp.candidate_names AS cp_candidates, cp.dispatch_tokens AS cp_tokens
 FROM function_index f JOIN objects o USING(obj)
 LEFT JOIN cp_function_index cp ON o.format='cp' AND cp.va=printf('0x%08x',f.off+0x108000)
 LEFT JOIN loads s ON s.obj=f.obj AND f.off>=s.off AND f.off<s.off+s.filesz AND (s.flags&1)!=0
 LEFT JOIN (SELECT obj,stub_off,name AS named_stub FROM plt) g ON g.obj=f.obj AND g.stub_off=f.off
 LEFT JOIN qualified_by_entry n ON n.obj=f.obj AND n.entry_off=f.off
 LEFT JOIN classes_by_entry v ON v.obj=f.obj AND v.target_off=f.off;
CREATE TABLE qualified_by_entry AS SELECT obj,entry_off,group_concat(DISTINCT candidate) AS qualified_candidates FROM names_candidates WHERE kind='qualified' GROUP BY obj,entry_off;
CREATE UNIQUE INDEX qualified_key ON qualified_by_entry(obj,entry_off);
CREATE TABLE classes_by_entry AS SELECT obj,target_off,group_concat(DISTINCT class_name) AS class_candidates FROM virtual_methods WHERE target_off IS NOT NULL GROUP BY obj,target_off;
CREATE UNIQUE INDEX classes_key ON classes_by_entry(obj,target_off);
CREATE VIEW symbol_references AS SELECT o.path,r.obj,r.section,r.idx,r.site,r.off,r.type AS relocation_type,r.addend,s.name,s.demangled,s.version,s.provider,s.shndx FROM relocations r JOIN symbols s ON s.obj=r.obj AND s.tab=r.symtab AND s.idx=r.symidx JOIN objects o ON o.obj=r.obj;
CREATE VIEW direct_calls AS SELECT o.path,c.*,p.name AS via_plt,f.exact_names AS target_names FROM calls_xrefs c JOIN objects o USING(obj) LEFT JOIN plt p ON p.obj=c.obj AND p.stub_off=c.target_off LEFT JOIN function_index f ON f.obj=c.obj AND f.off=c.target_off;
CREATE VIEW name_search AS
 SELECT path,table_name AS evidence, CASE WHEN off IS NOT NULL THEN printf('0x%x',off) END AS file_offset,demangled AS name FROM elf_symbols WHERE shndx!=0 AND name!=''
 UNION ALL SELECT path,'kernel:'||kind,CASE WHEN k.off IS NOT NULL THEN printf('0x%x',k.off) END,k.name FROM kernel_symbols k JOIN objects USING(obj)
 UNION ALL SELECT path,'RTTI',printf('0x%x',type_off),name FROM rtti_types JOIN objects USING(obj)
 UNION ALL SELECT path,'setting:'||printf('0x%x',id),NULL,name FROM model_settings JOIN objects USING(obj)
 UNION ALL SELECT path,'candidate:'||kind,printf('0x%x',entry_off),candidate FROM names_candidates JOIN objects USING(obj)
 UNION ALL SELECT 'cp/cpapp-b.bin','RTTI',printf('0x%x',f.off),t.name FROM cp_rtti_types t JOIN cp_offsets f ON f.va=t.typeinfo_va
 UNION ALL SELECT 'cp/cpapp-b.bin','candidate:'||kind,printf('0x%x',f.off),candidate_name FROM cp_names_candidates t JOIN cp_offsets f ON f.va=t.candidate_function_va
 UNION ALL SELECT 'cp/cpapp-b.bin','command',printf('0x%x',f.off),t.token FROM cp_tables_named t JOIN cp_offsets f ON f.va=t.target_va;
CREATE TABLE cp_offsets(va TEXT PRIMARY KEY,off INTEGER);
CREATE VIEW focus_evidence AS SELECT * FROM name_search WHERE name LIKE '%tracking%' OR name LIKE '%focus%' OR name LIKE '%faceinfo%' OR name LIKE '%eye_select%' OR name LIKE '%eyeaf%' OR name LIKE '%eye_af%' OR name LIKE '%::Minna::%' OR name LIKE '%::FC::%' OR name LIKE '%AfWindow%' OR name LIKE '%subject_recog%';
CREATE VIEW string_evidence AS SELECT o.path,x.*,l.kind,l.text FROM string_xrefs x JOIN objects o USING(obj) JOIN literals l ON l.obj=x.obj AND l.off=x.string_off;
"""
COUNTS = [
    "symbols",
    "relocations",
    "dwarf_names",
    "dwarf_lines",
    "function_index",
    "calls_xrefs",
    "literals",
    "string_xrefs",
    "names_candidates",
    "rtti_types",
    "rtti_bases",
    "rtti_vtables",
    "rtti_slots",
    "unwind",
    "pointers",
    "plt",
    "kernel_symbols",
    "model_settings",
]


def require(test, error):
    if not test:
        raise ValueError(error)


def check(raw, db):
    # Compare every original ELF record with the immutable image and check decoded BL destinations.
    checked = dict.fromkeys(("symbols", "calls", "cp_calls", "slots", "cp_slots", "objects"), 0)
    for obj, path, fmt in db.execute("SELECT obj,path,format FROM objects ORDER BY obj"):
        b = load(raw, path)
        checked["objects"] += 1
        if fmt == "cp":
            for va, code in db.execute("SELECT site_va,bytes_hex FROM cp_calls_xrefs"):
                off = int(va, 16) - 0x108000
                require(b[off : off + 4].hex() == code, (path, va))
                checked["cp_calls"] += 1
            for va, value in db.execute("SELECT slot_va,raw_ptr FROM cp_rtti_slots"):
                require(struct.unpack_from("<I", b, int(va, 16) - 0x108000)[0] == int(value, 16), (path, va))
                checked["cp_slots"] += 1
            continue
        secs = {
            n: (off, va, size, link)
            for n, off, va, size, link in db.execute(
                "SELECT no,off,va,size,link FROM sections WHERE obj=?", (obj,)
            )
        }
        for tab, idx, name, bind, typ, other, shndx, val, size in db.execute(
            "SELECT tab,idx,name,binding,type,other,shndx,value_hex,size FROM symbols WHERE obj=?", (obj,)
        ):
            pos = secs[tab][0] + 24 * idx
            namepos = secs[secs[tab][3]][0] + int.from_bytes(b[pos : pos + 4], "little")
            require(
                b[namepos : b.index(0, namepos)].decode("utf8", "backslashreplace") == name
                and b[pos + 4 : pos + 24]
                == struct.pack("<BBHQQ", bind * 16 + typ, other, shndx, int(val, 16), size),
                (path, tab, idx),
            )
            checked["symbols"] += 1
        ranges = [
            (off, off + size, va - off)
            for va, off, size in db.execute("SELECT va,off,filesz FROM loads WHERE obj=? AND flags&1", (obj,))
        ]

        def va(off, ranges=ranges):
            return off + next((bias for lo, hi, bias in ranges if lo <= off < hi), 0)

        for off, dest, method in db.execute(
            "SELECT site_off,target_off,method FROM calls_xrefs WHERE obj=?", (obj,)
        ):
            word = int.from_bytes(b[off : off + 4], "little")
            require(word & 0xFC000000 == 0x94000000, (path, off, "BL"))
            if method == "BL":
                disp = ((word & 0x1FFFFFF) - (word & 0x2000000)) * 4
                require(va(off) + disp == va(dest), (path, off, dest))
            checked["calls"] += 1
        for pos, point, idx, target in db.execute(
            "SELECT slot_off,address_point_off,idx,target_off FROM rtti_slots WHERE obj=?", (obj,)
        ):
            require(pos == point + 8 * idx and pos + 8 <= len(b), (path, pos))
            if fmt == "av-cam":
                require(
                    int.from_bytes(b[pos : pos + 8], "little") - 0xFFFFFFC001000000 == target, (path, pos)
                )
            checked["slots"] += 1
    for table in ("symbols", "calls_xrefs", "rtti_slots", "cp_calls_xrefs", "cp_rtti_slots", "objects"):
        key = table.replace("rtti_", "").replace("_xrefs", "")
        require(db.execute("SELECT count(*) FROM " + table).fetchone()[0] == checked[key], table)
    for q in [
        "SELECT count(*) FROM readelf_checks a WHERE num!=(SELECT count(*) FROM symbols b WHERE a.obj=b.obj AND a.table_name=b.table_name)",
        "SELECT count(*) FROM calls_xrefs c LEFT JOIN function_index f ON c.obj=f.obj AND c.target_off=f.off WHERE c.target_off IS NOT NULL AND f.obj IS NULL",
        "SELECT count(*) FROM rtti_slots c LEFT JOIN function_index f ON c.obj=f.obj AND c.target_off=f.off WHERE c.target_off IS NOT NULL AND f.obj IS NULL",
        "SELECT count(*) FROM symbols WHERE version_id>1 AND version IS NULL",
        "SELECT count(*) FROM symbol_references HAVING count(*)!=(SELECT count(*) FROM relocations)",
        "SELECT count(*) FROM plt HAVING count(*)!=(SELECT count(*) FROM relocations WHERE type=1026)",
        "SELECT count(*) FROM function_map WHERE format!='REL' AND image_va IS NULL",
    ]:
        require(db.execute(q).fetchone() in (None, (0,)), q)
    require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)], "integrity_check")
    return checked


def export(db, out, name, query):
    cur = db.execute(query)
    with (out / (name + ".tsv")).open("w", encoding="utf8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        w.writerow([c[0] for c in cur.description])
        w.writerows(cur)


def run(raw, index, out):
    out.mkdir()
    for file in ("symbols.sqlite3", "source.json"):
        shutil.copyfile(index / file, out / file)
    db = sqlite3.connect(out / "symbols.sqlite3")
    db.executescript("PRAGMA journal_mode=OFF; PRAGMA synchronous=OFF; PRAGMA cache_size=-196608;" + SQL)
    db.executemany(
        "INSERT INTO cp_offsets VALUES (?,?)",
        (
            (va, int(va, 16) - 0x108000)
            for (va,) in db.execute(
                "SELECT va FROM cp_function_index UNION SELECT typeinfo_va FROM cp_rtti_types UNION SELECT target_va FROM cp_tables_named WHERE target_va!='' UNION SELECT candidate_function_va FROM cp_names_candidates"
            )
        ),
    )
    counts = {obj: dict.fromkeys(COUNTS, 0) for (obj,) in db.execute("SELECT obj FROM objects")}
    for t in COUNTS:
        for obj, n in db.execute("SELECT obj,count(*) FROM " + t + " GROUP BY obj"):
            counts[obj][t] = n
    cpobj = db.execute("SELECT obj FROM objects WHERE format='cp'").fetchone()[0]
    for t in COUNTS:
        if t not in ("function_index", "kernel_symbols", "model_settings"):
            row = db.execute("SELECT 1 FROM sqlite_master WHERE name=?", ("cp_" + t,)).fetchone()
            if row:
                counts[cpobj][t] = db.execute("SELECT count(*) FROM cp_" + t).fetchone()[0]
    counts[cpobj]["string_xrefs"] = db.execute("SELECT count(*) FROM cp_names_xrefs").fetchone()[0]
    db.execute("CREATE TABLE coverage(obj INTEGER PRIMARY KEY," + ",".join(COUNTS) + ")")
    db.executemany(
        "INSERT INTO coverage VALUES (" + ",".join("?" * (len(COUNTS) + 1)) + ")",
        ((obj, *row.values()) for obj, row in counts.items()),
    )
    db.execute(
        "CREATE VIEW inventory AS SELECT o.*,"
        + ",".join("c." + t for t in COUNTS)
        + " FROM objects o JOIN coverage c USING(obj)"
    )
    db.commit()
    print("verifying", flush=True)
    verified = check(raw, db)
    require(
        db.execute("SELECT count(*) FROM function_map").fetchone()
        == db.execute("SELECT count(*) FROM function_index").fetchone(),
        "duplicated file offsets",
    )
    print(verified, flush=True)
    tables = {
        t: db.execute("SELECT count(*) FROM " + t).fetchone()[0]
        for (t,) in db.execute("SELECT name FROM sqlite_master WHERE type='table' ORDER BY name")
    }
    exports = {
        "focus_evidence": "SELECT * FROM focus_evidence ORDER BY path,name",
        "objects": "SELECT o.*,"
        + ",".join("c." + t for t in COUNTS)
        + " FROM objects o JOIN coverage c USING(obj) ORDER BY obj",
        "files": "SELECT * FROM files ORDER BY path",
        "elf_symbols": "SELECT * FROM elf_symbols",
        "function_index": "SELECT * FROM function_map",
        "model_settings": "SELECT *,printf('0x%04x',id) AS id_hex, CASE WHEN cell_va IS NOT NULL THEN printf('0x%x',cell_va) END AS cell_va_hex FROM model_settings",
        "names_candidates": "SELECT o.path,n.*,l.text FROM names_candidates n JOIN objects o USING(obj) JOIN literals l ON l.obj=n.obj AND l.off=n.string_off",
        "rtti_slots": "SELECT * FROM virtual_methods",
        "direct_calls": "SELECT * FROM direct_calls",
        "string_xrefs": "SELECT * FROM string_evidence",
        "relocations": "SELECT * FROM relocations",
    }
    for t in [
        "rtti_types",
        "rtti_bases",
        "rtti_vtables",
        "ambiguous_runs",
        "kernel_symbols",
        "dynamic",
        "sections",
        "loads",
        "dwarf_names",
        "dwarf_lines",
        "plt",
        "unwind",
        "pointers",
        "literals",
        "asset_scan",
        "readelf_checks",
    ]:
        exports[t] = "SELECT * FROM " + t
    for obj, path in db.execute(
        "SELECT obj,path FROM objects WHERE path IN ('usr/lib/appFw.so','usr/bin/im.elf','usr/lib/libmpr.so','system/av-cam.bin')"
    ):
        exports[Path(path).stem + "_functions"] = f"SELECT * FROM function_map WHERE obj={obj}"
    for name, sql in exports.items():
        print(name, flush=True)
        export(db, out, name, sql)
    db.close()
    manifest = {
        "version": "FX30 6.01 stock",
        "source": json.loads((out / "source.json").read_text()),
        "tables": tables,
        "verified": verified,
        "exports": exports,
        "sha256": {p.name: digest(p) for p in sorted(out.iterdir())},
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for arg in ("raw", "index", "out"):
        cli.add_argument(arg, type=Path)
    run(**vars(cli.parse_args()))
