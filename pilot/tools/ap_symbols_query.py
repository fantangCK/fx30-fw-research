"""Search the private FX30 stock index on Windows or Linux. Opens SQLite read-only."""

import argparse
import csv
import sqlite3
import sys
from pathlib import Path

if __package__:
    from . import local_paths as paths
else:
    import local_paths as paths

DEFAULT = paths.checked("analysis", "ap", "fx30_601") / "symbols.sqlite3"
VIEWS = {
    "names": ("name_search", "name", "path,evidence,file_offset,name"),
    "elf": (
        "elf_symbols",
        "demangled",
        "path,table_name,state,value_hex,section,size,demangled,version,provider",
    ),
    "debug": (
        "(SELECT path,d.* FROM dwarf_names d JOIN objects USING(obj))",
        "name",
        "path,tag,low_pc,high_pc,name,linkage,file,line",
    ),
    "classes": (
        "virtual_methods",
        "class_name",
        "path,class_name,type_off,address_point_off,idx,slot_off,target_off,symbol",
    ),
    "strings": (
        "(SELECT path,l.off,l.kind,l.text FROM literals l JOIN objects USING(obj) UNION ALL SELECT 'cp/cpapp-b.bin',f.file_offset,f.encoding,f.text FROM cp_literals f)",
        "text",
        "path,off,kind,text",
    ),
    "settings": (
        "(SELECT path,m.* FROM model_settings m JOIN objects USING(obj))",
        "name",
        "path,printf('0x%x',id) AS id,name,kind,cell_va,width",
    ),
    "files": ("files", "path", "path,kind,bytes,sha256,obj,symlink,parent_offset"),
}


def search(db, view, keyword, path, limit):
    source, field, cols = VIEWS[view]
    # instr deliberately treats C++ underscores, percent and wildcards literally.
    return db.execute(
        f"SELECT {cols} FROM {source} WHERE instr(lower({field}),lower(?)) AND instr(lower(path),lower(?)) LIMIT ?",
        (keyword, path, limit),
    )


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("keyword")
    cli.add_argument("--db", type=Path, default=DEFAULT)
    cli.add_argument("--view", choices=VIEWS, default="names")
    cli.add_argument("--path", default="")
    cli.add_argument("--limit", type=int, default=50, help="-1 returns every matching row")
    args = cli.parse_args()
    db = sqlite3.connect(args.db.resolve().as_uri() + "?mode=ro", uri=True)
    try:
        result = search(db, args.view, args.keyword, args.path, args.limit)
        writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
        writer.writerow([x[0] for x in result.description])
        writer.writerows(result)
    finally:
        db.close()


if __name__ == "__main__":
    main()
