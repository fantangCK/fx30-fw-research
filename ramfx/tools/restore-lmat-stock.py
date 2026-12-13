#!/usr/bin/env python3
"""Restore Stock Lmat bytes in the same local QEMU run that was patched."""

import argparse
import json
import os
from pathlib import Path
import signal
import time


def process_state(task):
    return (task / "stat").read_text().rsplit(")", 1)[1].split()[0]


def restore(stock_path, previous_path, fixture_path):
    first = json.loads(stock_path.read_text())
    second = json.loads(previous_path.read_text())
    if (first["run"], first["pid"]) != (second["run"], second["pid"]):
        raise ValueError("backups refer to different QEMU runs")
    pid = first["pid"]
    proc = Path(f"/proc/{pid}")
    run = first["run"]
    args = (proc / "cmdline").read_bytes().split(b"\0")
    if (proc / "comm").read_text().strip() != "qemu-system-aar" or not any(
        Path(os.fsdecode(arg)).name == run + ".cpio" for arg in args
    ):
        raise ValueError("the backed-up QEMU instance is no longer running")
    fixture = fixture_path.read_bytes()
    if len(fixture) != 0x7000:
        raise ValueError("invalid Lmat fixture length")
    stock_index = {int(item["host_va"], 16): item["stock"] for item in first["ranges"]}
    index_offsets = (43, 44, 47, 48)
    pack_slots = range(22, 29)
    bases = {address - 0xA5E - offset for address in stock_index for offset in index_offsets
             if all(address - offset + i in stock_index for i in index_offsets)}
    if len(bases) != 2 or len(stock_index) != 8:
        raise ValueError("unexpected index backup layout")
    previous = {int(item["host_va"], 16): bytes.fromhex(item["previous"])
                for item in second["ranges"]}
    regions = []
    for line in (proc / "maps").read_text().splitlines():
        fields = line.split()
        start, end = (int(value, 16) for value in fields[0].split("-"))
        if fields[1].startswith("rw") and end - start == 0x600000000:
            regions.append((start, end))
    changes = {}
    expected_pack_index = dict(zip(
        (0, 1, 6, 21, 22, 27, 41, 42, 43, 44, 45, 46, 47, 48),
        (22, 24, 23, 22, 24, 23, 26, 25, 27, 28, 26, 25, 27, 28),
    ))
    for base in sorted(bases):
        if not any(start <= base and base + len(fixture) <= end for start, end in regions):
            raise ValueError("backup addresses are outside QEMU guest RAM")
        index = base + 0xA5E
        pack_map = bytearray(fixture[0xA5E:0xA5E + 52])
        for i, value in expected_pack_index.items():
            pack_map[i] = value
        original_map = bytearray(previous[index])
        for i in index_offsets:
            original_map[i] = stock_index[index + i]
        if len(original_map) != 52 or original_map != fixture[0xA5E:0xA5E + 52]:
            raise ValueError("stock index preimage differs from the fixture")
        changes[index] = (bytes(original_map), bytes(pack_map))
        for slot in pack_slots:
            offset = 0xAA8 + slot * 768
            address = base + offset
            original = bytes(576) if slot < 26 else previous[address]
            if len(original) != 576:
                raise ValueError("invalid coefficient backup")
            changes[address] = (original, fixture[offset:offset + 576])

    fd = os.open(proc / "mem", os.O_RDWR)
    if process_state(proc) in ("T", "t", "Z"):
        os.close(fd)
        raise RuntimeError("QEMU is already stopped")
    written = {}
    try:
        os.kill(pid, signal.SIGSTOP)
        for _ in range(100):
            if all(process_state(task) == "T" for task in (proc / "task").iterdir()):
                break
            time.sleep(0.02)
        else:
            raise RuntimeError("QEMU did not stop")
        current = {addr: os.pread(fd, len(stock), addr) for addr, (stock, _) in changes.items()}
        all_stock = all(current[addr] == stock for addr, (stock, _) in changes.items())
        if not all_stock and any(current[addr] != active for addr, (_, active) in changes.items()):
            raise ValueError("live coefficients or indices differ from the selected pack")
        if not all_stock:
            for addr, (stock, _) in changes.items():
                written[addr] = current[addr]
                if os.pwrite(fd, stock, addr) != len(stock):
                    raise OSError("short Stock write")
        if any(os.pread(fd, len(stock), addr) != stock for addr, (stock, _) in changes.items()):
            raise OSError("Stock readback mismatch")
    except BaseException:
        for addr, prior in written.items():
            os.pwrite(fd, prior, addr)
            if os.pread(fd, len(prior), addr) != prior:
                raise OSError(f"could not restore pre-operation bytes at {addr:#x}")
        raise
    finally:
        os.kill(pid, signal.SIGCONT)
        os.close(fd)
    print(f"{run}: verified Stock in two index tables and 14 auxiliary coefficient slots"
          f"{' (already Stock)' if all_stock else ''}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock_indices", type=Path)
    parser.add_argument("previous_pack_backup", type=Path)
    parser.add_argument("active_pack_fixture", type=Path)
    args = parser.parse_args()
    restore(args.stock_indices, args.previous_pack_backup, args.active_pack_fixture)


if __name__ == "__main__":
    main()
