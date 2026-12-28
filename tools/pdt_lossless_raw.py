#!/usr/bin/env python3
"""FX30 PDT probe and full-snapshot restore tool.

The dedicated RAW-format write commands were retired: RAW file type and
ADC14 bit depth are handled by the RAMFX/Pilot paths instead. This tool
keeps the read-only probe and the generic snapshot restore.

Writes the BK4/PDT settings container only. It does not modify firmware
partitions and does not use FORMAT or FIRMUP commands.
"""

import argparse
import os
import sys
from pathlib import Path

from fx30_i18n import translate

from pdt_common import (
    check_environment,
    fail,
    ok,
    open_checked_session,
    print_cold_boot_steps,
    read_pdt,
    read_pdt_status,
    save_snapshot,
    step,
    validate_blob,
    warn,
    write_and_verify,
)

# QEMU oracle 实验（docs/pdt.md）测定：原厂菜单 setter 选中无损压缩时
# 唯一写入的是单字节"当前值"属性 0x913a2（BKID 0x2cf01d3），
# 4 字节数组 0x913a4-7（BKID 0x2cf01d4）保持不动——6.00 阴性根因即写错目标。
SINGLETON_TARGET_OFFSET = 0x913A2
TARGET_ARRAY_OFFSETS = range(0x913A4, 0x913A8)


def target_bytes(blob):
    return bytes([blob[SINGLETON_TARGET_OFFSET]]) + bytes(blob[o] for o in TARGET_ARRAY_OFFSETS)


def decode_raw_type(value):
    names = {
        0: "uncompressed",
        1: "lossless",
        2: "lossless L",
        3: "lossless M",
        4: "lossless S",
        5: "compressed",
    }
    return names.get(value, "unknown")


def print_target_state(blob, label):
    raw = target_bytes(blob)
    ok(f"{label}: singleton(0x913a2)={raw[0]:02x} ({decode_raw_type(raw[0])}) array(0x913a4-7)={raw[1:].hex()}")


def command_env(_args):
    return 0 if check_environment() else 1


def command_probe(_args):
    with open_checked_session(write_mode=False) as (pmca, dev):
        read_pdt_status(pmca, dev)
        step(translate('正在读取当前 mem1 PDT。'))
        blob = read_pdt(pmca, dev, from_memory=True)
        validate_blob(blob)
        save_snapshot(blob, "probe")
        print_target_state(blob, "current")
        return 0


def command_restore(args):
    path = Path(args.file).expanduser().resolve()
    if not path.is_file():
        raise RuntimeError(f"snapshot not found: {path}")
    blob = path.read_bytes()
    validate_blob(blob)

    with open_checked_session(write_mode=True) as (pmca, dev):
        step(f"Restoring snapshot: {path}")
        print_target_state(blob, "snapshot")

        if args.dry_run:
            warn("Dry-run only. Nothing was written.")
            return 0
        if not args.yes:
            raise RuntimeError(translate('恢复写入需要显式添加 --yes。'))

        before = read_pdt(pmca, dev, from_memory=True)
        save_snapshot(before, "restore_before")
        changes = [(off, before[off], blob[off]) for off in range(len(blob)) if before[off] != blob[off]]
        if not changes:
            ok("Snapshot already matches live mem1 PDT. No write needed.")
            return 0

        after, success = write_and_verify(pmca, dev, before, blob, changes, range(len(blob)))
        print_target_state(after, "after")
        if not success:
            return 2
        print_cold_boot_steps(translate('确认相机能正常开机。'))
        return 0


def build_parser():
    parser = argparse.ArgumentParser(
        description="FX30 PDT probe and snapshot restore. Firmware is not modified."
    )
    parser.add_argument("--pmca", help="path to Sony-PMCA-RE source tree")
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("env", help="one-shot environment check")
    p.set_defaults(func=command_env)

    p = sub.add_parser("probe", help="read-only session check and mem1 PDT snapshot")
    p.set_defaults(func=command_probe)

    p = sub.add_parser("restore", help="restore a full PDT snapshot")
    p.add_argument("file", help="snapshot .bin file")
    p.add_argument("--dry-run", action="store_true", help="validate without writing")
    p.add_argument("--yes", action="store_true", help="confirm restore write")
    p.set_defaults(func=command_restore)
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    if args.pmca:
        os.environ["PMCA_SRC"] = args.pmca
    try:
        return args.func(args)
    except KeyboardInterrupt:
        fail("Interrupted")
        return 130
    except Exception as exc:
        fail(str(exc))
        return 1


if __name__ == "__main__":
    sys.exit(main())
