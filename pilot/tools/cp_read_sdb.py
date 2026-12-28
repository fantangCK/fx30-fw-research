"""Read-only FX30 SDB CP memory probe for fan/thermal triage."""
from __future__ import annotations
import argparse, os, struct, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "upstream/tools"))
import sdb

def read(host: str, token: str, address: int, size: int) -> bytes:
    with sdb.connect(host, 5555, token) as sock:
        sock.sendall(f"CPMEM READ 0x{address:x} {size}\n".encode())
        reply = sdb.recv_line(sock)
        if reply != f"OK {size}":
            raise RuntimeError(f"{address:#x}: {reply}")
        return sdb.recv_exact(sock, size)

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("host", nargs="?", default="10.243.206.2")
    ap.add_argument("--address", action="append", type=lambda x: int(x, 0), default=[])
    ap.add_argument("--size", type=int, default=16)
    ap.add_argument("--out", type=Path)
    ns = ap.parse_args()
    token = os.environ.get("SDB_TOKEN")
    if not token: raise SystemExit("SDB_TOKEN is required")
    addresses = ns.address or [0x011F9600, 0x011F96A8, 0x011F9750, 0x011F97D0, 0x011F97F0, 0x011F9830]
    lines=[]
    for address in addresses:
        data=read(ns.host,token,address,ns.size)
        line=f"{address:#010x} {data.hex()} words=" + ",".join(f"{x:#010x}" for x in struct.unpack("<"+"I"*(len(data)//4),data))
        print(line); lines.append(line)
    if ns.out: ns.out.write_text("\n".join(lines)+"\n",encoding="utf-8")
    return 0
if __name__ == "__main__": raise SystemExit(main())
