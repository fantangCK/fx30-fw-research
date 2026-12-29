"""Read-only FX30 Wi-Fi SDB USB observations. IRQ counts are not cable levels."""
import argparse
import json
import os
from pathlib import Path
import re
import sys
import time
import struct

import rec_read_sdb

from usb_fsys_volume import LINUX_DEV, USB_ROWS, usb_block_path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "upstream/tools"))
import sdb

DWC = '/sys/devices/platform/soc/f1080000.usbs'
COMMAND = '; '.join((
    'cat /proc/uptime', 'pidof im.elf',
    'grep -E "CPU0|Beets$|vbus[01]$" /proc/interrupts',
    'cat /sys/class/extcon/extcon0/name /sys/class/extcon/extcon0/state',
    'echo UDC', 'cat /sys/class/udc/f10c0000.usb/state',
    'echo PM', f'cat {DWC}/power/runtime_status {DWC}/f10c0000.usb/power/runtime_status',
    'echo FUSB', 'cat /proc/udm/fusb', 'echo BUS', 'ls /sys/bus/usb/devices',
    'echo DISK', 'ls /sys/class/block | grep -E "^sd[a-z]+$"', 'echo END',
))


def _beets_fields(before, after, count):
    """Require one complete new group within a separately verified boot."""
    if ((before and not before.endswith('\n')) or not after.startswith(before)
            or not after.endswith('\n')):
        raise ValueError('Truncated or rotated Beets log')
    rows = after[len(before):].splitlines()
    if len(rows) != count:
        raise ValueError('Expected exactly one new Beets report')

    def entry(row):
        match = re.fullmatch(r'\[ *(\d+)\.(\d{6})\] USB Beets IF Driver: (.+)', row)
        if not match:
            raise ValueError('Invalid Beets log line')
        return int(match[1]) * 1000000 + int(match[2]), match[3].rstrip()

    last = entry(before.splitlines()[-1])[0] if before else -1
    fields = []
    for row in rows:
        stamp, text = entry(row)
        if stamp <= last:
            raise ValueError('Replayed or reordered Beets log')
        last = stamp
        fields.append(text)
    return fields


def beets_cc_delta(before, after):
    """Parse an existing READ_CC_POLARITY report, not a command or policy.

    0 means no logical attach reported, not a physical cable verdict. In SSB
    image mode even a CC1 report can come from an untouched command buffer.
    Never infer role, direction, VBUS or authorization from these lines.
    """
    query, ack, value = _beets_fields(before, after, 3)
    match = re.fullmatch(r'CC_POLARITY = 0x0([012])', value)
    if query != 'Test : READ_CC_POLARITY' or ack != 'Accepted' or not match:
        raise ValueError('Invalid Beets CC report')
    return dict(reported_cc=int(match[1]) or None)


def beets_delta(before, after):
    """Parse one newly printed Beets cache report from same-boot filtered logs.

    No proc writes. Callers bracket the query and check the boot separately.
    A new printk does not imply a new measurement or a restorable port policy.
    """
    fields = _beets_fields(before, after, 4)
    link, data, power, kind = fields
    if fields == ['Disconnected', 'Data Role : Unknown', 'Power Role : Unknown', 'Type : NOT_CONNECTED']:
        return dict(cc=None, data='Unknown', power='Unknown', type='NOT_CONNECTED')
    lane = re.fullmatch(r'Connected with CC([12])', link)
    role = re.fullmatch(r'Data Role : (UFP|DFP) \(communications_capable = [01], suspend_supported = [01]\)?', data)
    supply = re.fullmatch(r'Power Role : (Source|Sink) \((\d{1,5})mV/(\d{1,5})mA\)', power)
    if not lane or not role or not supply or kind not in (
            'Type : PowerDelivery -PD-', 'Type : other (non-PD USB Device)'):
        raise ValueError('Unresolved or inconsistent Beets cache report')
    return dict(cc=int(lane[1]), data=role[1], power=supply[1], type=kind[7:],
                reported_mv=int(supply[2]), reported_ma=int(supply[3]))


def irq_counts(lines):
    cpus = [line.split() for line in lines if line.strip().startswith('CPU0')]
    if len(cpus) != 1 or not all(re.fullmatch(r'CPU\d+', x) for x in cpus[0]):
        raise ValueError('Missing CPU columns')
    if len(set(cpus[0])) != len(cpus[0]):
        raise ValueError('Duplicate CPU columns')
    n = len(cpus[0])
    counts = {}
    for line in lines:
        row = line.split()
        if not row or row[-1] not in ('Beets', 'vbus0', 'vbus1'):
            continue
        if (row[-1] in counts or not re.fullmatch(r'\d+:', row[0]) or len(row) < n+2
                or not all(x.isdecimal() for x in row[1:n+1])):
            raise ValueError('Duplicate or malformed IRQ row')
        counts[row[-1]] = sum(map(int, row[1:n+1]))
    if len(counts) != 3:
        raise ValueError('USB IRQ counters unavailable')
    return counts


def parse(text):
    lines = text.splitlines()
    markers = ('soc:fusb_otg', 'UDC', 'PM', 'FUSB', 'BUS', 'DISK', 'END')
    if (len(lines) < 2 or lines[-1] != 'END'
            or tuple(line for line in lines if line in markers) != markers
            or not re.fullmatch(r'\d+(?:\.\d+)?\s+\d+(?:\.\d+)?', lines[0])
            or not re.fullmatch(r'[1-9]\d*', lines[1])):
        raise ValueError('Incomplete FX30 sample')

    def section(a, b):
        return lines[lines.index(a)+1:lines.index(b)]

    extcon = section('soc:fusb_otg', 'UDC')
    if not re.fullmatch(r'USB_HOST=[01] USB=[01]', ' '.join(extcon)):
        raise ValueError('Missing or malformed USB roles')
    rows = section('FUSB', 'BUS')
    raw = [line.strip() for line in rows if 'USB_OTG_VBUS_PORT1' in line or
           line.startswith(('extcon drd=', 'extcon typec orientation='))]
    return dict(uptime=float(lines[0].split()[0]), pid=int(lines[1]), irq=irq_counts(lines),
                extcon=extcon, udc=section('UDC', 'PM'),
                pm=section('PM', 'FUSB'), fusb=raw, bus=section('BUS', 'DISK'),
                disk=section('DISK', 'END'))


# A mapped executable segment is not evidence that Init or PreInit succeeded.
SERVICE_RE = (r'lib(IMDB|Obj|UsbControl|UsbBusPower|BusPower|NetServiceEther|'
              r'Infra(Fsys|UsbCmn|UsbHostStorage|Media(Common|Config|Detect|Mount)|MtpServer|MscServer))\.so')


def parse_services(text, pid):
    lines = text.splitlines()
    if (len(lines) < 5 or lines[0] != str(pid)
            or lines[-3:] != ['MAPS_OK', str(pid), 'END']):
        raise ValueError('Incomplete USB maps or im.elf changed')
    names = set()
    for row in lines[1:-3]:
        fields = row.split(maxsplit=5)
        if (len(fields) != 6 or fields[1] not in ('r-xp', 'r-xs')
                or not re.fullmatch('/usr/lib/' + SERVICE_RE, fields[5])):
            raise ValueError('Unexpected USB mapping')
        names.add(fields[5].rsplit('/', 1)[-1])
    if 'libIMDB.so' not in names:
        raise ValueError('No IMDB anchor in im.elf maps')
    return sorted(names)


THREAD_RE = r'(AppFw|Hotplug|UsbHostStorage|UsbControl|UsbControl_Port|UsbBusPower|BusPower)'


def parse_threads(text, pid):
    lines = text.splitlines()
    if (len(lines) < 5 or lines[0] != str(pid)
            or lines[-3:] != ['THREADS_OK', str(pid), 'END']):
        raise ValueError('Incomplete task list or im.elf changed')
    seen = set()
    threads = {}
    for row in lines[1:-3]:
        match = re.fullmatch(rf'/proc/{pid}/task/([1-9]\d*)/comm:{THREAD_RE}', row)
        if not match or int(match[1]) in seen:
            raise ValueError('Invalid USB thread record')
        tid = int(match[1])
        seen.add(tid)
        threads.setdefault(match[2], []).append(tid)
    if not threads.pop('AppFw', None):
        raise ValueError('No AppFw thread anchor')
    return threads


def _double_read(pid, one):
    if type(pid) is not int or pid < 1:
        raise ValueError('Invalid process')
    return f'pidof im.elf; {one} && echo NEXT; {one} && pidof im.elf; echo END'


def _stable_rows(text, pid, count):
    rows = text.splitlines()
    if (len(rows) != 2*count+4 or rows[0] != str(pid) or rows[count+1] != 'NEXT' or
            rows[-2:] != [str(pid), 'END'] or rows[1:count+1] != rows[count+2:-2]):
        raise ValueError('Incomplete disk data, node change or im.elf changed')
    return rows[1:count+1]


def _block_path(name):
    # Never interpolate an unvalidated network value in shell commands.
    if not re.fullmatch(r'sd[a-z]{1,13}', name):
        raise ValueError('Invalid disk')
    return '/sys/class/block/' + name


def disk_command(pid, name):
    base = _block_path(name)
    # FX30 BusyBox has ls -ld and -idL, but no usable readlink applet.
    return _double_read(pid, f'ls -ld {base} && ls -idL {base} && cat {base}/dev {base}/size {base}/ro '
                        f'{base}/queue/logical_block_size {base}/queue/physical_block_size')


def _inode(line, name):
    fields = line.split()
    if (len(fields) != 2 or fields[1] != _block_path(name) or
            not re.fullmatch(r'[1-9][0-9]{0,19}', fields[0]) or int(fields[0]) >= 1 << 64):
        raise ValueError('Invalid block inode')
    return int(fields[0])


def parse_disk(text, pid, name):
    """FX30 6.01 node_tbl join, never a mounted-volume or ownership verdict."""
    link, ino, dev, size, ro, logical, physical = _stable_rows(text, pid, 7)
    match = re.fullmatch(r'l[^>]+ /sys/class/block/([a-z]+) -> \.\./\.\./(devices/\S+)', link)
    if not match or match[1] != name or any(p in ('', '.', '..') for p in match[2].split('/')):
        raise ValueError('Invalid sysfs disk link')
    path = '/sys/' + match[2]
    if (not re.fullmatch(r'[0-9]+:[0-9]+', dev) or ro not in ('0', '1') or
            not re.fullmatch(r'[0-9]{1,17}', size) or int(size) >= 1 << 55 or
            any(not re.fullmatch(r'[1-9][0-9]{0,9}', v) or int(v) >= 1 << 32 for v in (logical, physical))):
        raise ValueError('Invalid block data')
    usb = usb_block_path(path, name)
    entry = None
    if usb and LINUX_DEV.get(name) == dev:
        fsys_id, _, media_config_id = USB_ROWS['/dev/' + name]
        entry = dict(fsys_id=fsys_id, media_config_id=media_config_id)
    return dict(node=name, dev=dev, bytes=int(size)*512, block_ro=ro == '1',
                usb_ancestor=usb, sony_usb_table=entry, sysfs_path=path, inode=_inode(ino, name),
                logical=int(logical), physical=int(physical))


def _interface(disk):
    path = disk['sysfs_path']
    hits = re.findall(r'/([1-9][0-9]*-[1-9][0-9]*(?:\.[0-9]+)*):([0-9]+\.[0-9]+)/', path)
    if not disk['usb_ancestor'] or not hits or not usb_block_path(path, disk['node']):
        raise ValueError('Missing USB interface')
    device, config = hits[-1]
    iface = device + ':' + config
    if len(iface) > 64 or f'/{device}/{iface}/' not in path:
        raise ValueError('Conflicting USB parent')
    return '/sys/bus/usb/devices/' + iface


def driver_command(pid, disk):
    base, iface = _block_path(disk['node']), _interface(disk)
    return _double_read(pid, f'ls -idL {base} && cat {iface}/bInterfaceClass && ls -ld {iface}/driver')


def parse_driver(text, pid, disk):
    """Produce only the independent block portion of a usb_fsys_volume capture."""
    ino, cls, link = _stable_rows(text, pid, 3)
    match = re.fullmatch(r'l[^>]+ ' + re.escape(_interface(disk)) +
                         r'/driver -> (?:\.\./)+bus/usb/drivers/(uas|usb-storage)', link)
    if _inode(ino, disk['node']) != disk['inode'] or cls != '08' or not match:
        raise ValueError('Changed disk or unverified mass storage driver')
    return dict(name=disk['node'], dev=disk['dev'], inode=disk['inode'], size_512=disk['bytes']//512,
                ro=int(disk['block_ro']), logical=disk['logical'], physical=disk['physical'],
                sysfs_path=disk['sysfs_path'], transport=match[1])


def storage_command(pid):
    # Filter links and mounts on the camera. No raw block opens, Fsys calls,
    # directory traversal on the media, or unrelated filenames in the report.
    return (f'pidof im.elf; cat /proc/filesystems && echo FS_OK; '
            f'{{ ls -l /proc/{pid}/fd && echo FD_OK; }} | '
            'grep -E " -> /dev/sd[a-z]+[0-9]*( [(]deleted[)])?$|^FD_OK$"; '
            f'{{ cat /proc/{pid}/mountinfo && echo MOUNTS_OK; }} | '
            'grep -E " /dev/sd[a-z]+[0-9]* |^MOUNTS_OK$"; pidof im.elf; echo END')


def parse_storage(text, pid):
    """Independent hints only. im.elf may open nodes without mounting a volume."""
    lines = text.splitlines()
    if (not lines or lines[0] != str(pid) or lines[-3:] != ['MOUNTS_OK', str(pid), 'END']
            or [s for s in lines if s in ('FS_OK', 'FD_OK', 'MOUNTS_OK')] !=
            ['FS_OK', 'FD_OK', 'MOUNTS_OK']):
        raise ValueError('Incomplete storage snapshot or im.elf changed')
    a, b = lines.index('FS_OK'), lines.index('FD_OK')
    block_fs, nodes, mounts = [], set(), []
    fs_rows = [row.split() for row in lines[1:a]]
    if ['nodev', 'sysfs'] not in fs_rows:
        raise ValueError('No sysfs anchor')
    for row in fs_rows:
        if (not row or row[:-1] not in ([], ['nodev']) or
                not re.fullmatch(r'[a-zA-Z0-9._-]+', row[-1])):
            raise ValueError('Invalid filesystem row')
        if len(row) == 1:
            block_fs.append(row[0])
    for row in lines[a+1:b]:
        match = re.fullmatch(r'l[^>]+\s\d+ -> /dev/(sd[a-z]+\d*)(?: \(deleted\))?', row)
        if not match:
            raise ValueError('Invalid block link')
        nodes.add(match[1])
    for row in lines[b+1:-3]:
        left, _, right = row.partition(' - ')
        fields, suffix = left.split(), right.split()
        if (len(fields) < 6 or len(suffix) != 3 or not fields[0].isdecimal() or
                not re.fullmatch(r'\d+:\d+', fields[2]) or
                not re.fullmatch(r'/dev/sd[a-z]+\d*', suffix[1])):
            raise ValueError('Invalid sd mount')
        modes = [[s for s in opts.split(',') if s in ('ro', 'rw')]
                 for opts in (fields[5], suffix[2])]
        if any(len(m) != 1 for m in modes):
            raise ValueError('Ambiguous mount options')
        mounts.append(dict(node=suffix[1][5:], dev=fields[2], fs=suffix[0],
                           mount_id=int(fields[0]), mode='ro' if ['ro'] in modes else 'rw'))
    return dict(block_fs=sorted(block_fs), im_block_nodes=sorted(nodes), linux_sd_mounts=mounts)


def verify_window(before, after):
    # No lock across SDB requests. An IRQ change can veto a sample, but
    # unchanged counters alone cannot prove continuous device identity.
    keys = ('pid', 'extcon', 'irq', 'udc', 'pm', 'fusb', 'bus', 'disk')
    if after['uptime'] < before['uptime'] or any(before[k] != after[k] for k in keys):
        raise ValueError('USB state changed during storage sample; discard snapshot')


# FX30 6.01 appFw. Only the three media ID words used by exec_mount and
# the source word copied to +852. Do not read record payloads or call getters.
MEDIA_FIELDS = (
    (0x292fd60, 0x822aab4, 4, struct.pack('<5I', 0xb002c780, 0xd294ae81, 0x91150000, 0x8b010000, 0xd65f03c0)),
    (0x2d08700, 0x822ab24, 4, struct.pack('<3I', 0xd2800e01, 0xd12483ff, 0xd2824308)),
    (0x2d0874c, 0x822ab94, 4, struct.pack('<3I', 0x9b014c00, 0xb941d400, 0xb900dfa0)),
    (0x29312a0, 0x822f940, 4, struct.pack('<5I', 0xf002c760, 0xd29e8001, 0x91150000, 0x8b010000, 0xd65f03c0)),
)


# Independent of the three exec_mount entries: the InfraInput callback indexes
# the full MediaConfig enumeration and returns early for media_index == 3.
CACHE_GUARDS = (
    (0x2e4f0ec, 0x968f298, 4, struct.pack('<4I', 0x90034200, 0xb9429800, 0x6b00027f, 0x54000448)),
    (0x2e4f100, 0x968f018, 12, struct.pack('<8I', 0xd2800501, 0x90034200, 0x93407e73, 0x91006000,
                                           0x9b010273, 0xb9400a60, 0x71000c1f, 0x54000320)),
    (0x2e4fba0, 0x968f020, 4, struct.pack('<5I', 0x52800061, 0x7100001f, 0x52800080, 0x1a811000, 0x17fffff5)),
)


def media_cache(read):
    def count():
        return struct.unpack('<I', read(0x968f298, 4))[0]

    n = count()
    if not 1 <= n <= 16:
        raise ValueError('Uninitialized or unsupported media table')
    # Only the ID, idOffset and media_index. Skip the queue, callback and handles.
    def sample():
        return [struct.unpack('<III', read(0x968f018 + 40*i, 12)) for i in range(n)]

    rows = sample()
    if count() != n or rows != sample() or count() != n:
        raise ValueError('Media enumeration changed')
    if (len({row[0] for row in rows}) != n or
            any(not mid or offset >= 16 or idx > 4 for mid, offset, idx in rows)):
        raise ValueError('Inconsistent media enumeration')
    return [dict(id=hex(mid), id_offset=offset, media_index=idx, callback_filtered=idx == 3)
            for mid, offset, idx in rows]


def media_model(snapshot):
    values = snapshot['first']
    if len(values) != 4 or values != snapshot['second']:
        raise ValueError('Media model changed during sample')
    # 0x2000 is from the historical Backup, not proof of a live mount.
    return dict(ids=[hex(n) for n in values[:3]], model_852=values[3],
                usb_id_indices=[i for i,n in enumerate(values[:3]) if n == 0x2000])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('host', nargs='?', default='10.243.206.2')
    ap.add_argument('--count', type=int, choices=range(1, 31), default=1)
    ap.add_argument('--services', action='store_true',
                    help='also sample USB and media libraries mapped in the same im.elf process')
    ap.add_argument('--threads', action='store_true',
                    help='include --services and one filtered USB task snapshot')
    ap.add_argument('--storage', action='store_true',
                    help='one-shot: Linux filesystems, im.elf sd links and Sony USB table matches')
    ap.add_argument('--media-model', action='store_true',
                    help='include --storage and double-read four verified FX30 6.01 appFw model words')
    ap.add_argument('--media-cache', action='store_true',
                    help='include --storage and read the verified FX30 media event routes, not mount status')
    args = ap.parse_args()
    if args.media_model or args.media_cache:
        args.storage = True
    if (args.threads or args.storage) and args.count != 1:
        ap.error('--threads and --storage are one-shot checks')
    token = os.getenv('SDB_TOKEN')
    if not token:
        ap.error('SDB_TOKEN required')
    for i in range(args.count):
        if i:
            time.sleep(1)
        data = sdb._run_shell_request(args.host, 5555, token, COMMAND)
        sample = parse(data.decode('ascii'))
        if args.services or args.threads or args.storage:
            pid = sample['pid']
            command = (f"pidof im.elf; grep -E ' r-x[ps] .*/usr/lib/{SERVICE_RE}$' "
                       f"/proc/{pid}/maps && echo MAPS_OK; pidof im.elf; echo END")
            maps = sdb._run_shell_request(args.host, 5555, token, command)
            sample['mapped'] = parse_services(maps.decode('ascii'), pid)
        if args.storage:
            raw = sdb._run_shell_request(args.host, 5555, token, storage_command(pid))
            storage = sample['storage'] = parse_storage(raw.decode('ascii'), pid)
            disks = sample['disk']
            if len(disks) > 8 or len(set(disks)) != len(disks):
                raise ValueError('Ambiguous disk list')
            storage['sd_devices'] = []
            for name in disks:
                raw = sdb._run_shell_request(args.host, 5555, token, disk_command(pid, name))
                disk = parse_disk(raw.decode('ascii'), pid, name)
                if disk['usb_ancestor']:
                    raw = sdb._run_shell_request(args.host, 5555, token, driver_command(pid, disk))
                    disk['block'] = parse_driver(raw.decode('ascii'), pid, disk)
                storage['sd_devices'].append(disk)
            if args.media_model:
                storage['appfw'] = media_model(rec_read_sdb._read_snapshot(args.host, token, MEDIA_FIELDS))
            if args.media_cache:
                storage['media_cache'] = rec_read_sdb._read_verified(args.host, token, CACHE_GUARDS, media_cache)
            end = parse(sdb._run_shell_request(args.host, 5555, token, COMMAND).decode('ascii'))
            verify_window(sample, end)
            storage['end_uptime'] = end['uptime']
        if args.threads:
            command = (f"pidof im.elf; grep -E '^{THREAD_RE}$' /proc/{pid}/task/*/comm "
                       "&& echo THREADS_OK; pidof im.elf; echo END")
            tasks = sdb._run_shell_request(args.host, 5555, token, command)
            sample['threads'] = parse_threads(tasks.decode('ascii'), pid)
        print(json.dumps(sample, ensure_ascii=True), flush=True)


if __name__ == '__main__':
    main()
