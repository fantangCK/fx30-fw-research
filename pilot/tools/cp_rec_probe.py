"""FX30 6.01: bracket two fixed CP PinMgr reads with AP REC and USB snapshots.

Read-only evidence, not an encoder feed, a media-ready check or a recording gate.
No automatic retries. Run once per manually established camera state.
"""
import argparse
import json
import os
import struct
import time

import cp_read_sdb
import rec_read_sdb
import usb_role_probe

# Thumb: PinMgr object address + JudgeRecStart call, set/clear paths,
# and the SetMode path comparing both 64-bit fields. See usb-ssd-fx30.md.
GUARDS = (
    (0x1C0388, bytes.fromhex('4bf2d000c0f2151090f85d1000296ad090f8882090f8a4101143090609d0e2f779f9')),
    (0x1A28AE, bytes.fromhex('012584f86d5084f86e5084f87080')),
    (0x1A29C0, bytes.fromhex('04f190030fcb59405040084378d106204621002200230025a0f04df5012084f86d5084f86f00')),
    (0x1B021E, bytes.fromhex('88f004f363880546')),
    (0x638836, bytes.fromhex('4bf2d000c0f2151080bd')),
    (0x1B049E, bytes.fromhex('95f86d00002800f0ef81a94659f8902fca46d9f80410d9f80c305af8080f59405040084340f0e081')),
)
PIN_MGR = 0x0115B0D0
# +0x6c..0x9f only. Never follow pointers or log intervening fields.
FIELDS = struct.Struct('<xBBB32xQQ')


def observe(read, ap, usb, pause=time.sleep):
    start = usb()
    before = ap()
    for addr, code in GUARDS:
        if read(addr, len(code)) != code:
            raise ValueError(f'FX30 6.01 PinMgr code mismatch at {addr:#x}')

    def sample():
        begin = time.monotonic()
        data = read(PIN_MGR + 0x6C, FIELDS.size)
        end = time.monotonic()
        if len(data) != FIELDS.size:
            raise ValueError('Incomplete PinMgr sample')
        gate, start_byte, stop_byte, a, b = FIELDS.unpack(data)
        return dict(begin=round(begin, 3), end=round(end, 3), flag_6d=gate,
                    flag_6e=start_byte, flag_6f=stop_byte, count_90=a, count_98=b)

    first = sample()
    pause(1)
    second = sample()
    after = ap()
    finish = usb()
    if start['pid'] != finish['pid'] or finish['uptime'] < start['uptime']:
        raise ValueError('im.elf PID changed or uptime regressed')
    # Endpoints only; do not treat a stable interval as atomic, or vote with CP.
    state = 'UNKNOWN'
    if before['first'] == before['second'] == after['first'] == after['second']:
        state = rec_read_sdb.consensus(before['first'], after['second'])
    return dict(ap_consensus=state, ap=[before, after], cp=[first, second], usb=[start, finish])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host', nargs='?', default='10.243.206.2')
    host = parser.parse_args().host
    token = os.getenv('SDB_TOKEN')
    if not token:
        parser.error('SDB_TOKEN required')

    def usb():
        raw = usb_role_probe.sdb._run_shell_request(host, 5555, token, usb_role_probe.COMMAND)
        return usb_role_probe.parse(raw.decode('ascii'))

    result = observe(lambda addr, n: cp_read_sdb.read(host, token, addr, n),
                     lambda: rec_read_sdb.sample(host, token), usb)
    print(json.dumps(result))


if __name__ == '__main__':
    main()
