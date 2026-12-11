#!/usr/bin/env python3
"""Post-process fx30_vm_tables.h: hoist every single-line blob definition
(static const uint8_t vbNN[..] = {...};) above the first table that uses it.
The generator emits blobs inline at first-use position, which can land inside
an array initializer; this script reorders them to right after the header block.
Idempotent."""
import re
import sys

def main(inp, outp):
    lines = open(inp, encoding="utf-8").read().splitlines()
    pat = re.compile(r"^static const uint8_t vb\d+\[\d+\] = \{.*\};$")
    blobs = [ln for ln in lines if pat.match(ln)]
    rest = [ln for ln in lines if not pat.match(ln)]
    # header block = everything up to and including the struct vm_patch decl
    cut = 0
    for i, ln in enumerate(rest):
        if ln.startswith("struct vm_patch"):
            cut = i + 1
            break
    if not cut:
        sys.stderr.write("struct vm_patch declaration not found\n")
        return 1
    out = rest[:cut] + [""] + blobs + [""] + rest[cut:]
    with open(outp, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else sys.argv[1]))
