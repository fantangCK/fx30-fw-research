#!/usr/bin/env python3
"""Offline FX30 dmesg timeline. Run: python usb_host_timeline.py [--json] LOG ...

Each file is independent, even for overlapping filtered captures. Only explicit
DWC3 host init opens a window. Keep teardown for at most two seconds (analysis
cutoff, not a firmware timeout), never across another init or clock rollback.
Storage attribution requires a local usb-storage -> scsi hostN binding. Missing
lines mean unknown; attachment and positive geometry are observations, not
proof of continued availability, media identity, mounting or write access.
"""
import argparse
import json
from pathlib import Path
import re


TAIL_US = 2_000_000
STAMP = re.compile(r'^\s*(?:<\d+>)?\s*\[\s*(\d+)\.(\d{1,9})\]\s*(.*)')
ROLE = re.compile(r'dwc3 (\S+): host (init|exit)\s*$')
PORT = r'(\d+-[1-9]\d*(?:\.\d+)*)'
NEW = re.compile(r'usb ' + PORT + r': new (\S+) USB device number (\d+)\b')
DROP = re.compile(r'usb ' + PORT + r': USB disconnect, device number (\d+)\b')
MSC = re.compile(r'usb-storage ' + PORT + r':\d+\.\d+: USB Mass Storage device detected\b')
BIND = re.compile(r'scsi host(\d+): usb-storage ' + PORT + r':\d+\.\d+\b')
SCSI = re.compile(r'(scsi|sd) ((\d+):\d+:\d+:\d+):\s+(.*)')
DISK = re.compile(r'\[(sd[a-z]+)\]\s+(.*)')
PARTS = re.compile(r'(sd[a-z]+):((?: +\1[1-9][0-9]*)+) *$')
SIZE = re.compile(r'(\d+) (\d+)-byte logical blocks\b')
LIMITS = 'Observations only. Mount, SSD identity, write access and exit cause: unknown.'


class Window:
    def __init__(self, controller, now, line):
        self.data = dict(controller=controller, start_us=now, start_line=line,
                         exit_us=None, duration_us=None, end='eof', events=[],
                         disk_attachments=[], capacities=[])
        self.ports = {}  # path -> USB device number, or None if filtered
        self.dropped = set()
        self.lost_nodes = set()
        self.disks = {}  # disk -> (port, SCSI address) after positive geometry only
        self.hosts = {}  # SCSI host number -> path

    def close(self, now, line):
        self.data.update(exit_us=now, exit_line=line, end='exit',
                         duration_us=now - self.data['start_us'])

    def observe(self, now, line, msg):
        exit_us = self.data['exit_us']

        def emit(kind, port, **details):
            lost = port in self.dropped or details.get('address') in self.lost_nodes
            phase = 'post_disconnect' if lost else 'host'
            if exit_us is not None:
                phase = 'post_exit'
                details['after_exit_us'] = now - exit_us
            self.data['events'].append(dict(kind=kind, port=port, phase=phase,
                                            time_us=now, line=line, **details))
            return phase == 'host'

        # Never learn a new device from teardown. Exclude root hubs (usbN).
        if m := DROP.match(msg):
            port, number = m.groups()
            if port in self.ports and self.ports[port] in (None, number):
                emit('disconnect', port, number=number)
                self.dropped.add(port)
            return
        if exit_us is None:
            if m := NEW.match(msg):
                port, speed, number = m.groups()
                self.disks = {d: pair for d, pair in self.disks.items() if pair[0] != port}
                self.hosts = {h: p for h, p in self.hosts.items() if p != port}
                self.dropped.discard(port)
                self.ports[port] = number
                emit('usb_new', port, number=number, speed=speed)
                return
            if m := MSC.match(msg):
                port = m[1]
                self.ports.setdefault(port, None)
                emit('msc', port)
                return
            if m := BIND.match(msg):
                host, port = m.groups()
                self.ports.setdefault(port, None)
                self.disks = {d: pair for d, pair in self.disks.items()
                              if not pair[1].startswith(host + ':')}
                self.hosts.pop(host, None)
                if port not in self.dropped:
                    self.hosts[host] = port
                    emit('scsi_host', port, host=host)
                return

            # The partition scan has only a disk name. Never join it across
            # unplug, host reassignment or a gap in positive geometry.
            if m := PARTS.fullmatch(msg):
                disk, nodes = m[1], m[2].split()
                if disk in self.disks and len(nodes) == len(set(nodes)):
                    port, address = self.disks[disk]
                    if port not in self.dropped and address not in self.lost_nodes:
                        emit('partition_scan', port, disk=disk, address=address, nodes=nodes)
                return

        m = SCSI.match(msg)
        if not m or m[3] not in self.hosts:
            return
        driver, addr, host, body = m.groups()
        port = self.hosts[host]
        if driver == 'scsi':
            if body.startswith('Direct-Access'):
                emit('direct_access', port, address=addr)
            return
        m = DISK.match(body)
        if not m:
            return
        disk, text = m.groups()
        fields = dict(address=addr, disk=disk)
        if m := SIZE.match(text):
            blocks, size = map(int, m.groups())
            live = emit('capacity', port, blocks=blocks, block_bytes=size, **fields)
            self.disks.pop(disk, None)
            if live and blocks and size:
                self.disks[disk] = port, addr
                self.data['capacities'].append(dict(disk=disk, bytes=blocks * size))
        elif text.startswith('Attached SCSI disk'):
            if emit('disk_attached', port, **fields):
                self.data['disk_attachments'].append(disk)
        elif re.match(r'Read Capacity(?:\(\d+\))? failed\b', text, re.I):
            self.disks.pop(disk, None)
            emit('capacity_failed', port, **fields)
        elif re.match(r'Synchronize Cache(?:\(\d+\))? failed\b', text, re.I):
            emit('sync_failed', port, **fields)
        elif text.startswith('Asking for cache data failed'):
            emit('cache_failed', port, **fields)
        elif text.startswith('event_disconnect_node'):
            emit('node_disconnect', port, **fields)
            self.lost_nodes.add(addr)
        elif re.search(r'\b(?:failed|error|offline)\b', text, re.I):
            emit('disk_error', port, **fields)


def parse(lines):
    """Return windows in capture order, with integer microseconds and 1-based lines."""
    windows = []
    current = None
    previous = -1
    if isinstance(lines, str):
        lines = lines.splitlines()
    for line, raw in enumerate(lines, 1):
        stamp = STAMP.match(raw)
        if not stamp:
            continue
        seconds, fraction, msg = stamp.groups()
        now = int(seconds) * 1_000_000 + int(fraction[:6].ljust(6, '0'))
        if current and now < previous:
            if current.data['exit_us'] is None:
                current.data['end'] = 'clock_reset'
            current = None
        previous = now
        if m := ROLE.match(msg):
            controller, action = m.groups()
            if action == 'init':
                if current and current.data['exit_us'] is None:
                    current.data['end'] = 'next_init'
                current = Window(controller, now, line)
                windows.append(current.data)
            elif (current and current.data['controller'] == controller
                  and current.data['exit_us'] is None):
                current.close(now, line)
        elif current:
            stop = current.data['exit_us']
            if stop is not None and (now - stop > TAIL_US or NEW.match(msg)
                                     or BIND.match(msg) or MSC.match(msg)):
                current = None
            else:
                current.observe(now, line, msg)
    return windows


def seconds(us):
    return '?' if us is None else f'{us // 1000000}.{us % 1000000:06d}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('logs', type=Path, nargs='+', help='saved text file(s)')
    parser.add_argument('--json', action='store_true')
    args = parser.parse_args()
    reports = []
    for path in args.logs:
        if not path.is_file():
            parser.error(f'not a regular file: {path}')
        try:
            with path.open(encoding='utf-8-sig', errors='replace') as stream:
                reports.append(dict(file=path.name, windows=parse(stream)))
        except OSError as exc:
            parser.error(str(exc))
    if args.json:
        print(json.dumps(dict(limits=LIMITS, reports=reports), indent=2))
        return
    print(LIMITS)
    for report in reports:
        print(f"{report['file']}: {len(report['windows'])} Host windows")
        for i, w in enumerate(report['windows'], 1):
            print(f"#{i} {seconds(w['start_us'])} -> {seconds(w['exit_us'])} "
                  f"({w['end']}, {seconds(w['duration_us'])} s)")
            disks = ','.join(w['disk_attachments']) or '-'
            sizes = ','.join(f"{c['disk']}:{c['bytes']}B" for c in w['capacities']) or '-'
            print(f"  During Host before disconnect: attached={disks} capacity={sizes}")
            for event in w['events']:
                details = ' '.join(f'{k}={v}' for k, v in event.items()
                                   if k not in ('time_us', 'phase', 'kind', 'line'))
                print(f"  {seconds(event['time_us'])} {event['phase']} {event['kind']} {details}")


if __name__ == '__main__':
    main()
