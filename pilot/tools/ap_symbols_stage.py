"""Stage the pinned, already decoded FX30 6.01 FDAT on Linux ext4, without running guest code."""

import argparse
import hashlib
import importlib.util
import json
import struct
import subprocess
import tarfile
from pathlib import Path

FDAT = "cf203c1384d90e3621cb30830123105b347d84690f00fe4d86973942debcecdc"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def stage(fdat, out, importer):
    if digest(fdat) != FDAT:
        raise ValueError("expected verified FX30 6.01 fdat.bin")
    out = out.resolve()
    if subprocess.check_output(["stat", "-f", "-c", "%T", out.parent], text=True).strip() != "ext2/ext3":
        raise ValueError("stage in a fresh ext4 directory")
    spec = importlib.util.spec_from_file_location("fx30_import", importer)
    kit = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(kit)
    out.mkdir(mode=0o700)
    with fdat.open("rb") as f:
        head = f.read(512)
        off, size = struct.unpack_from("<II", head, 0x44)
        f.seek(off)
        sq = out / "update.squashfs"
        sq.write_bytes(f.read(size))
        subprocess.run(["unsquashfs", "-no-xattrs", "-d", out / "updater", sq], check=True)
        f.seek(struct.unpack_from("<I", head, 0x30)[0])
        with tarfile.open(fileobj=f, mode="r:") as tar:
            tar.extractall(out / "payload", filter="data")
    with tarfile.open(out / "payload/0750_nor_loader/loader_nor.tar") as tar:
        tar.extractall(out / "nor", filter="data")
    dev = out / "payload/0700_part_image/dev"
    for idx, mount in [(3, "system"), (8, "cp"), (7, "root"), (15, "usr")]:
        extract = kit.extract_fat if idx in (3, 8) else kit.extract_ext2
        extract(dev / f"nflasha{idx}", out / mount)
    kit.extract_ext2(out / "system/initrd.img", out / "initrd")
    info = {
        "fdat_sha256": FDAT,
        "importer_sha256": digest(importer),
        "partitions": {p.name: digest(p) for p in sorted(dev.iterdir())},
    }
    (out / "source.json").write_text(json.dumps(info, indent=2) + "\n")
    print(info)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("fdat", type=Path)
    cli.add_argument("out", type=Path)
    cli.add_argument("importer", type=Path, help="local fx30-qemu runtime/analysis/fx30_import.py")
    stage(**vars(cli.parse_args()))
