#!/usr/bin/env python3
"""Read-only FX30 6.01 rootfs checks. Never execute anything from the image."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def inspect(root):
    checks = {}
    for rel, digest in {
        'usr/lib/libWlanResource.so': '76fe66f7c763a452c2986514b3485a62791e7750d52ffa89b31b820e4cb9eb91',
        'usr/lib/libmpr.so': '2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce',
        'cp/cpapp-b.bin': 'fc4cda0ea998e3f8a11563198415e8a20884edebf12ad052b408be8d2ea48226',
    }.items():
        path = root / rel
        checks[rel] = path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == digest
    for rel in ('usr/bin/wpa_supplicant', 'usr/sbin/dhcpcd', 'usr/sbin/iw'):
        path = root / rel
        checks[rel] = path.is_file() and bool(path.stat().st_mode & 0o111)
    fs = root / 'usr/lib/libInfraFsys.so'
    symbols = set()
    if fs.is_file():
        lines = subprocess.check_output(['readelf', '--dyn-syms', '-W', str(fs)], text=True)
        for line in lines.splitlines():
            fields = line.split()
            if len(fields) >= 8 and fields[3:6] == ['FUNC', 'GLOBAL', 'DEFAULT'] and fields[6] != 'UND':
                symbols.add(fields[7])
    for name in ('Fsys_Open', 'Fsys_Read', 'Fsys_Write', 'Fsys_Flush'):
        checks[name] = name in symbols
    cp = root / 'cp/cpapp-b.bin'
    data = cp.read_bytes() if cp.is_file() else b''
    for name, va in [('MonitorLut', 0xc43efc), ('PanelColor', 0xc44004),
                     ('PanelColorMode', 0xc44030), ('PanelColorTemperature', 0xc4405c)]:
        offset = va - 0x108000
        record = data[offset:offset+44]
        ptr = int.from_bytes(record[4:8], 'little') - 0x108000
        cls = 'VdfDisplayCmdSet' + name
        label = f'N3VDF{len(cls)}{cls}E\0'.encode()
        checks[name] = (len(record) == 44 and ptr >= 0 and data.startswith(label, ptr)
                        and int.from_bytes(record[20:24], 'little') == 0x65a34b
                        and int.from_bytes(record[28:32], 'little') == 0x65a30b)
    return checks


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('rootfs', type=Path)
    results = inspect(parser.parse_args().rootfs)
    print(json.dumps({'static_checks': results, 'runtime_verified': False}, indent=2))
    raise SystemExit(0 if all(results.values()) else 1)
