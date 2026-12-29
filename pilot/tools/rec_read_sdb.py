"""Read-only FX30 6.01 REC consensus via the Pilot appFw API. Never sends a key."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import struct
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "upstream/tools"))
import sdb

# Exactly the four address-returning leaves and cells in precapture/movie_input.h.
FIELDS = (
    (0x293DAE8, 0x8322C18, 0xF002C700, 0x91440800, 0x911B6000),
    (0x293DB10, 0x8322C28, 0xF002C700, 0x91440800, 0x911BA000),
    (0x2944114, 0x8364DA4, 0x9002C6E0, 0x91451000, 0x91219000),
    (0x294413C, 0x8364DB4, 0x9002C6E0, 0x91451000, 0x9121D000),
)


def consensus(a, b):
    if a == b == (0, 0, 1, 1):
        return "STBY"
    if a == b and a in ((1, 1, 0, 1), (1, 1, 1, 0), (1, 1, 0, 0)):
        return "REC"
    return "UNKNOWN"


def _read_verified(host, token, fields, collect):
    def base():
        with sdb.connect(host, 5555, token) as sock:
            sock.sendall(b"APMEM BASE\n")
            reply = sdb.recv_line(sock)
            if not reply.startswith("OK 0x"):
                raise RuntimeError("appFw unavailable")
            addr = int(reply[3:], 16)
            if addr <= 0 or addr & 4095:
                raise RuntimeError("unexpected appFw mapping")
            return addr

    def read(offset, size):
        with sdb.connect(host, 5555, token) as sock:
            sock.sendall(f"APMEM READ {start + offset:#x} {size}\n".encode())
            if sdb.recv_line(sock) != f"OK {size}":
                raise RuntimeError("appFw read failed")
            return sdb.recv_exact(sock, size)

    start = base()
    for leaf, _, _, expected in fields:
        if read(leaf, len(expected)) != expected:
            raise RuntimeError("FX30 6.01 getter mismatch")
    result = collect(read)
    if base() != start:
        raise RuntimeError("appFw changed during sample")
    return result


def _read_snapshot(host, token, fields):
    def collect(read):
        begin = time.monotonic()
        a, b = (tuple(int.from_bytes(read(cell, size), "little") for _, cell, size, _ in fields)
                for _ in range(2))
        end = time.monotonic()
        return dict(begin=round(begin, 3), end=round(end, 3), first=a, second=b)

    return _read_verified(host, token, fields, collect)


def sample(host, token):
    fields = tuple((leaf, cell, 4, struct.pack("<5I", op1, 0x91150000, op3, op4, 0xD65F03C0))
                   for leaf, cell, op1, op3, op4 in FIELDS)
    data = _read_snapshot(host, token, fields)
    data["state"] = consensus(data["first"], data["second"])
    return data


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("host", nargs="?", default="10.243.206.2")
    ap.add_argument("--count", type=int, default=1)
    args = ap.parse_args()
    token = os.environ.get("SDB_TOKEN")
    if not token or not 1 <= args.count <= 60:
        ap.error("SDB_TOKEN and a count in 1..60 are required")
    for i in range(args.count):
        if i:
            time.sleep(1)
        print(json.dumps(sample(args.host, token)), flush=True)


if __name__ == "__main__":
    main()
