"""FX30 6.01 read-only SDB observations: CP words, AP REC state or Linux temperatures."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import time

CLIENT = Path(__file__).resolve().parents[1] / "upstream/tools/sdb.py"
sys.path.insert(0, str(CLIENT.parent))
import sdb

DEFAULT_HOST = "10.243.206.2"
THERMAL_COMMAND = (
    'ls -ld /sys/class/thermal /sys/class/hwmon /sys/class/power_supply 2>&1; '
    'for f in /sys/class/thermal/thermal_zone*/type /sys/class/thermal/thermal_zone*/temp '
    '/sys/class/hwmon/hwmon*/name /sys/class/hwmon/hwmon*/temp*_input '
    '/sys/class/hwmon/hwmon*/temp*_label /sys/class/power_supply/*/temp; '
    'do [ -e "$f" ] || continue; echo "$f"; cat "$f" 2>&1; done; echo TEMP_CHECK_END'
)


def cp_read(host: str, token: str, address: int, size: int) -> bytes:
    with sdb.connect(host, 5555, token) as sock:
        sock.sendall(f"CPMEM READ 0x{address:x} {size}\n".encode())
        reply = sdb.recv_line(sock)
        if reply != f"OK {size}":
            raise RuntimeError(f"{address:#x}: {reply}")
        return sdb.recv_exact(sock, size)


# Exactly the four address-returning leaves and cells in precapture/movie_input.h.
REC_FIELDS = (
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


def read_verified(host, token, fields, collect):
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


def read_snapshot(host, token, fields):
    def collect(read):
        begin = time.monotonic()
        a, b = (tuple(int.from_bytes(read(cell, size), "little") for _, cell, size, _ in fields)
                for _ in range(2))
        end = time.monotonic()
        return dict(begin=round(begin, 3), end=round(end, 3), first=a, second=b)

    return read_verified(host, token, fields, collect)


def rec_sample(host, token):
    fields = tuple((leaf, cell, 4, struct.pack("<5I", op1, 0x91150000, op3, op4, 0xD65F03C0))
                   for leaf, cell, op1, op3, op4 in REC_FIELDS)
    data = read_snapshot(host, token, fields)
    data["state"] = consensus(data["first"], data["second"])
    return data


def report_thermal(host):
    result = subprocess.run([sys.executable, str(CLIENT), host, 'shell', THERMAL_COMMAND],
                            timeout=15, stdout=subprocess.PIPE, check=True)
    sys.stdout.buffer.write(result.stdout)
    if not result.stdout.rstrip().endswith(b'TEMP_CHECK_END'):
        raise SystemExit('Incomplete SDB temperature report.')


def report_cp(args, token):
    addresses = args.address or [0x011F9600, 0x011F96A8, 0x011F9750, 0x011F97D0, 0x011F97F0, 0x011F9830]
    lines = []
    for address in addresses:
        data = cp_read(args.host, token, address, args.size)
        words = ','.join(f'{x:#010x}' for (x,) in struct.iter_unpack('<I', data))
        line = f'{address:#010x} {data.hex()} words={words}'
        print(line)
        lines.append(line)
    if args.out:
        args.out.write_text('\n'.join(lines) + '\n', encoding='utf-8')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action', required=True)
    cp = commands.add_parser('cp', help='read CP words for fan and thermal triage')
    rec = commands.add_parser('rec', help='double-read the AP recording state')
    thermal = commands.add_parser('thermal', help='read Linux temperature nodes')
    for command in (cp, rec, thermal):
        command.add_argument('host', nargs='?', default=DEFAULT_HOST)
    cp.add_argument('--address', action='append', type=lambda value: int(value, 0))
    cp.add_argument('--size', type=int, default=16, help='bytes per address, in 4-byte words')
    cp.add_argument('--out', type=Path)
    rec.add_argument('--count', type=int, default=1, help='samples, 1..60')
    args = parser.parse_args(argv)
    token = os.environ.get('SDB_TOKEN')
    if not token:
        parser.error('SDB_TOKEN is required')
    if args.action == 'thermal':
        return report_thermal(args.host)
    if args.action == 'cp':
        if args.size <= 0 or args.size % 4:
            parser.error('--size must be a positive multiple of four')
        return report_cp(args, token)
    if not 1 <= args.count <= 60:
        parser.error('--count must be in 1..60')
    for i in range(args.count):
        if i:
            time.sleep(1)
        print(json.dumps(rec_sample(args.host, token)), flush=True)


if __name__ == '__main__':
    main()
