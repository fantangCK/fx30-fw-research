"""Offline FX30 6.01 Fsys volume comparison. No device access or write authorization."""
import argparse
import json
import os
from pathlib import Path
import re
import stat
import struct


U64 = (1 << 64) - 1
FILESYSTEMS = {1: 'FAT12', 2: 'FAT16', 3: 'FAT32', 4: 'exFAT'}
STATUS = {1: 'wp', 2: 'ro', 4: 'bbo', 0x40: 'nom', 0x80: 'fake'}
# Linux whole-disk identifiers, separate from the firmware tables.
LINUX_DEV = {'sda': '8:0', 'sdb': '8:16', 'sdc': '8:32', 'sdd': '8:48'}
# Exact intersection of Fsys, MediaConfig and both MediaCommon tables.
# Values: Fsys ID, row ELF VA, MediaConfig ID (not DriveInfo.type).
USB_ROWS = {
    '/dev/sda': (0x1a, 0xb3a50, 0xd600),
    '/dev/sdb': (0x1b, 0xb3a78, 0xd610),
    '/dev/sdc': (0x1c, 0xb3aa0, 0xd620),
    '/dev/sdd': (0x1d, 0xb3ac8, 0xd630),
}


def decode_drive_info(raw):
    if len(raw) != 0x88:
        raise ValueError('DriveInfo must be 0x88 bytes')
    keys = ('status type blockSize recordingUnit guaranteeUnit allocationUnit '
            'allocationUnit64 speedClass id_hex transferRate filesystemType '
            'pgType pgLoopType numOfStream lfn_byte').split()
    fields = dict(zip(keys, struct.unpack_from('<HH4I4xQH64s2xIH2x3IB', raw)))
    fields['id_hex'] = fields['id_hex'].hex()
    status = fields['status']
    fields['flags'] = [name for mask, name in STATUS.items() if status & mask]
    fields['unknown_bits'] = status & ~sum(STATUS)
    fields['filesystem'] = FILESYSTEMS.get(fields['filesystemType'])
    return fields


def decode_free_space(raw):
    if len(raw) != 0x34:
        raise ValueError('FreeSpace must be 0x34 bytes')
    keys = ('totalCluster freeCluster freeBlockCluster freeAllocationUnitCluster '
            'freeClusterInCurrentAU stateFreeClusterInCurrentAU bytePerSector '
            'sectorPerCluster bytesPerDirEnt').split()
    fields = dict(zip(keys, struct.unpack_from('<9I', raw)))
    cluster = fields['bytePerSector'] * fields['sectorPerCluster']
    fields['total_bytes'] = fields['totalCluster'] * cluster
    fields['free_bytes'] = fields['freeCluster'] * cluster
    return fields


# A strict capture envelope, not another firmware ABI. Unsigned integer widths
# describe the input representation. In particular, bool is not a valid number.
POINTERS = 'fsys_base drive_ptr row_ptr row_data_ptr p_ptr'.split()
UINTS = dict.fromkeys(POINTERS + ['sample_ns', 'p_total_sector'], 64)
UINTS.update(device_id=8, mutex_id=8, filesystem_type=16, p_status=32)
TEXT = 'session letter external_letter mount_name open_name'.split()
HEX = {'g_fsys_hex': 0x200, 'drive_info_hex': 0x88, 'free_space_hex': 0x34}
BLOCK_UINTS = dict(inode=64, size_512=64, logical=32, physical=32, ro=1)
BLOCK_TEXT = 'name dev sysfs_path transport'.split()


def _check_fields(obj, numbers, strings, extra=()):
    if not isinstance(obj, dict):
        raise ValueError('expected JSON object')
    diff = set(obj) ^ (set(numbers) | set(strings) | set(extra))
    if diff:
        raise ValueError(f'missing or unexpected keys: {sorted(diff)}')
    for key, bits in numbers.items():
        if type(obj[key]) is not int or not 0 <= obj[key] < 1 << bits:
            raise ValueError(f'{key}: expected uint{bits}')
    for key in strings:
        if not isinstance(obj[key], str) or not obj[key].strip() or not obj[key].isprintable():
            raise ValueError(f'{key}: expected nonempty printable string')


def _parse(snapshot):
    _check_fields(snapshot, UINTS, TEXT, [*HEX, 'block'])
    _check_fields(snapshot['block'], BLOCK_UINTS, BLOCK_TEXT)
    result = snapshot.copy()
    for key, size in HEX.items():
        text = snapshot[key]
        if not isinstance(text, str) or len(text) != 2 * size or not re.fullmatch('[0-9a-fA-F]+', text):
            raise ValueError(f'{key}: expected {size} hex-encoded bytes')
        result[key] = bytes.fromhex(text)
    return result


def usb_block_path(path, name):
    # Only examine captured text, never resolve it on this host.
    parts = path.split('/')
    if (parts[:3] != ['', 'sys', 'devices'] or parts[-2:] != ['block', name]
            or any(p in ('', '.', '..') for p in parts[1:])):
        return False
    roots = [i for i, part in enumerate(parts) if re.fullmatch(r'usb[0-9]+', part)]
    if len(roots) != 1 or not re.fullmatch(r'usb[1-9][0-9]*', parts[roots[0]]):
        return False
    root = roots[0]
    prefix = parts[root][3:] + '-'
    j = root + 1
    end = len(parts) - 2  # exclude block/name
    while j < end:
        device = parts[j]
        if not device.startswith(prefix) or not re.fullmatch('[1-9][0-9]*', device[len(prefix):]):
            return False
        j += 1
        # A hub's child may be directly below the device. Only the leaf
        # must have its own matching interface before the SCSI subtree.
        if j < end and parts[j].startswith(device + ':'):
            if not re.fullmatch(r'[0-9]+\.[0-9]+', parts[j][len(device)+1:]):
                return False
            j += 1
            if j == end or not parts[j].startswith(device + '.'):
                return not any(re.match(r'[0-9]+-', p) for p in parts[j:end])
        prefix = device + '.'
    return False


def _power2(n):
    return n > 0 and (n & (n - 1)) == 0


def _inspect(s):
    issues = []
    drive = decode_drive_info(s['drive_info_hex'])
    space = decode_free_space(s['free_space_hex'])
    b = s['block']
    table = struct.unpack('<64Q', s['g_fsys_hex'])
    d, letter, device = s['drive_ptr'], s['letter'], s['device_id']
    for key in POINTERS:
        if not s[key] or s[key] % 8:
            issues.append(f'{key}: null or unaligned')
    if not re.fullmatch('[A-Z]', letter) or letter != s['external_letter']:
        issues.append('external letter mismatch or invalid')
    elif table[ord(letter) - ord('A')] != d or table[:26].count(d) != 1:
        issues.append('letter -> drive missing, conflicting or ambiguous')
    if device >= 38 or table[26 + device] != d or table[26:].count(d) != 1:
        issues.append('device ID -> drive missing, conflicting or ambiguous')
    row = USB_ROWS.get(s['open_name'])
    if not row or s['mount_name'] != s['open_name'] or s['open_name'] != '/dev/' + b['name']:
        issues.append('USB node not supported or mount/open/block names differ')
    if row and (device != row[0] or s['mutex_id'] != 8 or s['row_ptr'] != s['fsys_base'] + row[1]):
        issues.append('Fsys row address, ID or mutex mismatch')
    if s['p_ptr'] != s['row_data_ptr'] + 0x18:
        issues.append('P does not match opened row data')
    if not drive['filesystem'] or drive['filesystemType'] != s['filesystem_type']:
        issues.append('unknown or conflicting filesystemType')
    if drive['id_hex'] in ('00' * 64, 'ff' * 64):
        issues.append('insufficient DriveInfo ID evidence')
    if drive['status'] or s['p_status']:
        issues.append('nonzero DriveInfo or P status')
    if drive['status'] != (s['p_status'] & 0xef):
        issues.append('DriveInfo status differs from P copy mask')
    if not s['p_total_sector']:
        issues.append('zero P total sector')

    if not b['inode']:
        issues.append('missing block identity')
    if b['dev'] != LINUX_DEV.get(b['name']):
        issues.append('block identity: dev does not match whole disk')
    if not usb_block_path(b['sysfs_path'], b['name']) or b['transport'] not in ('uas', 'usb-storage'):
        issues.append('USB block ancestry or transport unconfirmed')
    if b['ro']:
        issues.append('block ro')
    capacity = b['size_512'] * 512
    logical, physical = b['logical'], b['physical']
    if not 0 < capacity <= U64:
        issues.append('invalid block capacity')
    if not (_power2(logical) and 512 <= logical <= 4096 and _power2(physical)
            and logical <= physical <= capacity and capacity % logical == 0):
        issues.append('invalid block geometry')
    sectors = space['sectorPerCluster']
    if (not _power2(sectors) or space['bytePerSector'] != logical
            or sectors * logical > 32 * 1024 * 1024):
        issues.append('invalid or conflicting volume geometry')
    if not space['totalCluster'] or space['freeCluster'] > space['totalCluster']:
        issues.append('invalid cluster counts')
    if max(space['total_bytes'], space['free_bytes']) > U64:
        issues.append('volume byte count overflow')
    if space['total_bytes'] > capacity:
        issues.append('cluster region exceeds block capacity')
    return dict(issues=issues, letter=letter, open_name=s['open_name'], device_id=device,
                config_id_from_table=row[2] if row else None, p_status=s['p_status'],
                p_total_sector=s['p_total_sector'], drive_info=drive, free_space=space,
                block=b, block_bytes=capacity)


def validate_pair(first, second):
    """Compare two JSON objects; ValueError means malformed, not negative evidence."""
    a, b = _parse(first), _parse(second)
    reports = [_inspect(a), _inspect(b)]
    changes = [key for key in a if key not in ('sample_ns', 'block') and a[key] != b[key]]
    offsets = {key: [i for i, (x, y) in enumerate(zip(a[key], b[key])) if x != y]
               for key in HEX if key in changes}
    changes.extend('block.' + key for key in a['block'] if a['block'][key] != b['block'][key])
    if a['drive_info_hex'][0x22:0x62] != b['drive_info_hex'][0x22:0x62]:
        changes.append('DriveInfo.ID')
    ordered = a['sample_ns'] < b['sample_ns']
    ok = ordered and not changes and not any(r['issues'] for r in reports)
    return dict(diagnostic_only=True, consistent=ok, ordered=ordered, changed=changes,
                changed_byte_offsets=offsets, samples=reports)


def _unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'duplicate key: {key}')
        result[key] = value
    return result


def load_snapshot(filename):
    path = Path(filename)
    if str(path).startswith(('//', '\\\\')) or (os.name == 'nt' and ':' in str(path)[len(path.drive):]):
        raise ValueError('local snapshot file required')
    if os.name == 'posix' and path.resolve().parts[:2] in (('/', 'sys'), ('/', 'proc'), ('/', 'dev')):
        raise ValueError('expected an offline snapshot outside device and kernel trees')
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError('regular snapshot file required')
    with path.open('rb') as stream:
        raw = stream.read(65537)
    if len(raw) > 65536:
        raise ValueError('snapshot exceeds 64 KiB')
    return json.loads(raw.decode('utf-8-sig'), object_pairs_hook=_unique)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('first')
    parser.add_argument('second')
    args = parser.parse_args(argv)
    try:
        report = validate_pair(load_snapshot(args.first), load_snapshot(args.second))
    except (ValueError, OSError, RecursionError) as exc:
        print(json.dumps({'diagnostic_only': True, 'error': str(exc)}))
        return 2
    print(json.dumps(report, indent=2))
    return 0 if report['consistent'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
