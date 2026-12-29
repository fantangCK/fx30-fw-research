"""Offline FX30 6.01 UPM reports. All inputs are local files."""
import argparse
from pathlib import Path
import struct


KEYWORDS = ('temperature', 'box', 'heat', 'framework', 'front', 'senser')
LOG_ENTRY = struct.Struct('<64sII')


def callers(lines):
    count = 0
    for line in lines:
        if 'CALL26' in line and any(word in line for word in KEYWORDS):
            print(line.strip())
            count += 1
            if count == 81:  # Match the original report limit.
                break


def jumps(module, lines):
    symbols = {}
    for line in lines:
        fields = line.split()
        if len(fields) >= 5 and 'R_AARCH64_CALL26' in fields[2]:
            symbols[int(fields[0], 16)] = fields[4]
    # FX30 upm.ko: signed instruction offsets at .rodata + 0x574.
    offsets = struct.unpack_from('<45b', module, 0x2de00 + 0x574)
    for index, offset in enumerate(offsets, 1):
        target = 0xba58 + 4 * offset
        print(f"idx {index:2d} code={index:#04x} stub={target:#x} -> {symbols.get(target, '?')}")


def logs(data, start, end):
    # Count the whole group even when only a subset of entries is printed.
    for phase in range(LOG_ENTRY.size):
        hits = []
        for pos in range(phase, len(data) - LOG_ENTRY.size + 1, LOG_ENTRY.size):
            raw, route, command = LOG_ENTRY.unpack_from(data, pos)
            if not 0x80 <= route >> 24 <= 0x83:
                continue
            name = raw.partition(b'\0')[0]
            if all(32 <= c < 127 for c in name):
                hits.append((pos, name.decode('ascii'), route, command))
        if len(hits) < 3:
            continue
        print(f'### phase={phase:#x} count={len(hits)} range={hits[0][0]:#x}..{hits[-1][0]:#x}')
        for pos, name, route, command in hits:
            if start <= pos <= end:
                print(f'  {pos:#08x} {name:<40s} route={route:#010x} cmd={command:#010x}')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action', required=True)
    calls = commands.add_parser('callers', help='filter CALL26 relocations by thermal keywords')
    table = commands.add_parser('jumps', help='list the 45 UPM command targets')
    table.add_argument('module', type=Path, help='FX30 6.01 upm.ko')
    for command in (calls, table):
        command.add_argument('relocations', type=Path, help='text relocation listing')
    log = commands.add_parser('logs', help='list log command groups in a local shared library')
    log.add_argument('library', type=Path)
    log.add_argument('start_hex', nargs='?', type=lambda x: int(x, 16), default=0)
    log.add_argument('end_hex', nargs='?', type=lambda x: int(x, 16), default=1 << 60)
    args = parser.parse_args(argv)
    if args.action == 'logs':
        return logs(args.library.read_bytes(), args.start_hex, args.end_hex)
    with args.relocations.open(encoding='utf-8') as lines:
        if args.action == 'callers':
            return callers(lines)
        return jumps(args.module.read_bytes(), lines)


if __name__ == '__main__':
    main()
