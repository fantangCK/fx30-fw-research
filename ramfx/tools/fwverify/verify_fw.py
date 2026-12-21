#!/usr/bin/env python3
"""Validate the AP/CP firmware pair before a RAMFX camera build."""
from __future__ import annotations
import argparse, hashlib, json, re, sys
from pathlib import Path

def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("manifest", type=Path)
    ap.add_argument("firmware_root", type=Path)
    ns = ap.parse_args()
    spec = json.loads(ns.manifest.read_text(encoding="utf-8"))
    root = ns.firmware_root.resolve()
    errors = []
    for name in ("ap", "cp"):
        item = spec.get(name)
        if not item or not item.get("path"):
            errors.append(f"{name}: missing manifest entry")
            continue
        path = (root / item["path"]).resolve()
        if root not in path.parents and path != root:
            errors.append(f"{name}: path escapes firmware root")
            continue
        if not path.is_file():
            errors.append(f"{name}: missing {path}")
            continue
        got = digest(path)
        if item.get("sha256") and got.lower() != item["sha256"].lower():
            errors.append(f"{name}: sha256 mismatch {got}")
        data = path.read_bytes()[: max(4096, int(item.get("scan_bytes", 1 << 20)))]
        pattern = item.get("version_regex")
        if pattern and not re.search(pattern.encode(), data):
            errors.append(f"{name}: version marker not found")
        print(f"{name}: {path.name} sha256={got}")
    if errors:
        for error in errors: print(f"firmware guard: {error}", file=sys.stderr)
        return 1
    print("CP/AP firmware guard OK")
    return 0
if __name__ == "__main__": sys.exit(main())