"""FX30 LCDCal offline replay: stock CP getters -> Thumb filter -> stock dispatch.

Only selected instructions run. The source, stack, route and register page are
private Unicorn memory. No SDB calls, firmware patches or camera writes.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
from struct import pack, unpack, unpack_from, pack_into
import sqlite3
from contextlib import closing
import subprocess
import sys
import tempfile

from unicorn import (Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_PROT_READ, UC_PROT_WRITE,
                     UC_PROT_EXEC, UC_HOOK_MEM_WRITE, UC_HOOK_CODE)
from unicorn.arm_const import (UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_R4, UC_ARM_REG_R9)
from cp_image import BASE, identity, sha

TESTS = Path(__file__).resolve().parents[1] / 'modules/tests'
SOURCE, REG = 0x1D69EE8, 0xF42A7000
SP, PLAN, ROUTE, FILTER, END = 0x2008000, 0x2010000, 0x2010400, 0x2100000, 0x2100800
STAGE = SP + 0x14
RW, RX = UC_PROT_READ | UC_PROT_WRITE, UC_PROT_READ | UC_PROT_EXEC


def require(ok, message):
    if not ok:
        raise ValueError(message)


def verify_analysis(image, directory):
    """Cross-check actual Thumb call sites, not inferred C++ method names."""
    manifest = json.loads((directory / 'manifest.json').read_text(encoding='utf8'))
    require(manifest['image'] == identity(image) and int(manifest['base'], 0) == BASE,
            'symbol manifest does not describe this image')
    for name in ('calls_xrefs.tsv', 'function_index.tsv'):
        require(sha((directory / name).read_bytes()) == manifest['sha256'][name],
                f'changed export: {name}')
    calls = {0xb32efa: 0xb0f2cc, 0xb330c4: 0xb0f2cc, 0xb0f2e4: 0xb2d0ac,
             0xb0f12c: 0x4fb230, 0xb2d0ce: 0x4fb230,
             0x4fb2fa: 0xb1af94, 0x4fb302: 0xb1b7f2, 0x4fb30a: 0xb1c228,
             0x4fba9c: 0xb31e42, 0x4fbaa4: 0xb31692, 0x4fbaac: 0xb31f42}
    uri = (directory / 'symbols.sqlite3').resolve().as_uri() + '?mode=ro&immutable=1'
    with closing(sqlite3.connect(uri, uri=True)) as db:
        for addr in set(calls.values()):
            rows = db.execute('SELECT isa FROM function_index WHERE va=?', (f'{addr:#010x}',))
            require(rows.fetchall() == [('Thumb',)], f'unexpected function at {addr:#x}')
        for site, target in calls.items():
            rows = db.execute("SELECT target_va,bytes_hex FROM calls_xrefs WHERE site_va=? "
                              "AND isa='Thumb' AND target_isa='Thumb' AND mnemonic='bl' "
                              "AND method='flow'", (f'{site:#010x}',))
            expected = (f'{target:#010x}', image[site-BASE:site-BASE+4].hex())
            require(rows.fetchall() == [expected], f'call mismatch at {site:#x}')
    print('LCD symbols: 3 scheduler edges + 2 callers + 3 getters + 3 dispatch calls verified')


def baseline(snapshot):
    if snapshot is None:
        curves = [[0] + [i*26+c for i in range(1, 48)] + [1280] for c in range(3)]
        return pack('<9H', 512, 0, 0, 0, 512, 0, 0, 0, 512) + b''.join(
            pack('<49H', *curve) for curve in curves), tuple(range(12))
    from lcd_read_sdb import view_candidate
    view = snapshot['ap_view']
    require(view['candidate'] in ('live_still', 'single_photo') and
            view_candidate(view['models']) == view['candidate'], 'not a still view')
    require(snapshot['refresh']['pending'] == 0 and not snapshot['refresh']['event_17'],
            'refresh in progress; use a stable source snapshot')
    row = snapshot['outputs'][0]
    require(snapshot['channel0_active'] and row['output'] == 1 and
            row['descriptor'] == [48, 48, 1, 1] and row['stage'] == '6400000000000000' and
            snapshot['gates'] == [1, 1, 1] and snapshot['matrix_override'] == 0,
            'not the default active output path')
    data = pack('<9h', *snapshot['matrix']) + b''.join(pack('<49H', *c) for c in snapshot['curves'])
    require(len(data) == 312 and hashlib.sha256(data).hexdigest() == snapshot['calibration_digest'],
            'calibration input mismatch')
    return data, tuple(snapshot['auxiliary'])


def stage(data, aux):
    return data[18:] + b'\xa5\xa5' + pack('<12H', *aux) + data[:18]


def expected_page(stock, target):
    # Independent mask oracle. Matrix pairs are high/low, except the last
    # coefficient. Curve pairs are low/high. Preserve every unrelated bit.
    result = bytearray(stock)

    def put(offset, shift, value):
        word, = unpack_from('<I', result, offset)
        pack_into('<I', result, offset, (word & ~(2047 << shift)) | ((value & 2047) << shift))

    for i, v in enumerate(unpack_from('<9H', target)):
        put(0x300 + 4*(i//2), 16 if i < 8 and not i % 2 else 0, v)
    for c, offset in enumerate((0x400, 0x480, 0xc00)):
        for i, v in enumerate(unpack_from('<49H', target, 18+c*98)):
            put(offset + 4*(i//2), 16*(i % 2), v)
    return bytes(result)


class Replay:
    def __init__(self, image, code, data, aux):
        info = identity(image)
        require(info['variant'] in ('stock', 'project-uipc'), 'unsupported CP variant')
        from lcd_read_sdb import CP_CODE, CP_HASH, verify
        verify(lambda a, n: image[a-BASE:a-BASE+n], CP_CODE, CP_HASH)
        print('FX30 6.01 CP:', info['variant'], info['sha256'])
        require(0 < len(code) < END-FILTER, 'invalid Thumb fixture')
        self.data, self.aux = data, aux
        self.u = u = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for page in (0x4fb000, 0xb1a000, 0xb1b000, 0xb1c000, 0xb31000, 0xb0a000, 0x1102000):
            u.mem_map(page, 4096, RX if page != 0x1102000 else UC_PROT_READ)
            u.mem_write(page, image[page-BASE:page-BASE+4096])
        u.mem_map(FILTER, 4096, RX)
        u.mem_write(FILTER, code)
        u.mem_map(SP-4096, 8192, RW)
        u.mem_map(PLAN, 4096, UC_PROT_READ)
        u.mem_map(REG, 4096, RW)
        u.mem_write(REG, bytes([0xa5])*4096)
        for page in {(SOURCE+off) & ~4095 for off in (0x53e6, 0x54d4, 0x566b, 0x82ac)}:
            u.mem_map(page, 4096, UC_PROT_READ)
        u.mem_write(SOURCE+0x82ac, b'\1\1')
        u.mem_write(SOURCE+0x53e6, b'\1')
        u.mem_write(SOURCE+0x54d4, data[:18])
        u.mem_write(SOURCE+0x54fa, pack('<9H3B', *aux))
        for c in range(3):
            u.mem_write(SOURCE+0x552a+c*0x70, data[18+c*98:18+(c+1)*98])
        self.writes = []
        u.hook_add(UC_HOOK_MEM_WRITE, self.track, begin=REG, end=REG+4095)

    def track(self, u, access, address, size, value, arg):
        self.writes.append((address-REG, size))

    def run(self, start, end):
        self.u.emu_start(start | 1, end, count=20000)
        require(self.u.reg_read(UC_ARM_REG_PC) == end and self.u.reg_read(UC_ARM_REG_SP) == SP,
                f'unexpected stop or stack imbalance from {start:#x}')

    def dispatch(self, target=None, scene=1, output=1, hdmi=0, recording=0, private=1, epoch=2):
        u = self.u
        self.writes.clear()
        u.mem_write(SP, b'\xa5'*0x168)
        u.reg_write(UC_ARM_REG_SP, SP)
        u.reg_write(UC_ARM_REG_R4, 0)
        u.reg_write(UC_ARM_REG_R9, output)
        # Only the three actual stock gather calls and three push calls.
        # No scheduler, brightness reload or peripheral acknowledgment.
        self.run(0x4fb2f6, 0x4fb30e)
        require(u.mem_read(STAGE, 338) == stage(self.data, self.aux), 'stock gather mismatch')
        if target is not None:
            plan = pack('<3I', 1, 2, scene) + self.data + target + pack('<12H', *self.aux)
            u.mem_write(PLAN, plan)
            u.mem_write(ROUTE, pack('<10I', 1, epoch, scene, 0, output, 0, 1, private, hdmi, recording))
            for reg, value in ((UC_ARM_REG_R0, STAGE), (UC_ARM_REG_R1, PLAN),
                               (UC_ARM_REG_R2, ROUTE), (UC_ARM_REG_LR, END | 1)):
                u.reg_write(reg, value)
            self.run(FILTER, END)
            accepted = (output == 1 and not hdmi and not recording and private == 1
                        and epoch == 2 and scene in (1, 2))
            require(u.reg_read(UC_ARM_REG_R0) == int(accepted), 'route check failed')
            want = stage(target if accepted else self.data, self.aux)
            require(u.mem_read(STAGE, 338) == want, 'filter damaged stage')
        require(not self.writes, 'filter touched output directly')
        self.run(0x4fba98, 0x4fbab0)
        require(len(self.writes) == (168 if output else 0) and all(n == 4 for _, n in self.writes),
                'unexpected stock callback writes')
        return bytes(u.mem_read(REG, 4096))


class Scheduler:
    """Real channel loop and pending setter/consumer, not the event source.

    Only run the verified default gather and push blocks in the colour call.
    Stub the three other callees; do not model their hardware side effects.
    """
    pending = 0x1d9a3e0
    route = 0x15862d0

    def __init__(self, image, cp):
        self.cp, self.pages, self.calls = cp, [], []
        self.u = u = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for page in (0xb0f000, 0xb2d000, 0x4fb000, 0x4fa000):
            u.mem_map(page, 4096, RX)
            u.mem_write(page, image[page-BASE:page-BASE+4096])
        for page in (SP-4096, self.pending & ~4095, self.route & ~4095, END & ~4095):
            u.mem_map(page, 4096, RW)
        u.mem_write(self.route, pack('<5I', 1, 3, 3, 3, 3))
        for addr in (0x4fb230, 0x4fbb14, 0x4faf70, 0xb2d70c):
            u.hook_add(UC_HOOK_CODE, self.callback, begin=addr, end=addr)

    def callback(self, u, address, size, arg):
        self.calls.append(address)
        require(u.mem_read(self.pending, 4) == pack('<I', 1), 'pending cleared too early')
        if address == 0x4fb230:
            require(not u.reg_read(UC_ARM_REG_R0), 'wrong channel')
            self.pages.append(self.cp.dispatch())
        u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))

    def run(self, start):
        self.calls.clear()
        u = self.u
        for reg, value in ((UC_ARM_REG_SP, SP), (UC_ARM_REG_LR, END | 1),
                           (UC_ARM_REG_R0, 0), (UC_ARM_REG_R1, 1)):
            u.reg_write(reg, value)
        u.emu_start(start | 1, END, count=500)
        require(u.reg_read(UC_ARM_REG_PC) == END and u.reg_read(UC_ARM_REG_SP) == SP,
                'unexpected scheduler exit')
        return unpack('<I', u.mem_read(self.pending, 4))[0]

    def consume(self):
        require(self.run(0xb0f2cc) == 0 and self.calls == [0x4fb230, 0x4fbb14, 0x4faf70, 0xb2d70c],
                'expected one channel-0 refresh then clear')
        return self.pages[-1]


def schedule_trial(image, cp, stock):
    sched = Scheduler(image, cp)
    require(not sched.run(0xb0f2cc) and not sched.calls, 'unexpected idle dispatch')
    require(sched.run(0xb2d098) == 1, 'request not set')
    sched.u.mem_write(sched.route, pack('<I', 3))
    require(sched.run(0xb0f2cc) == 1 and not sched.calls, 'inactive route consumed request')
    sched.u.mem_write(sched.route, pack('<I', 1))
    original = cp.data
    require(original[:2] == pack('<H', 512), 'unsupported lab baseline')
    cp.data = pack('<H', 573) + original[2:]
    cp.u.mem_write(SOURCE+0x54d4, cp.data[:4])
    require(sched.consume() == expected_page(stock, cp.data), 'trial dispatch mismatch')
    cp.data = original
    cp.u.mem_write(SOURCE+0x54d4, original[:4])
    require(sched.run(0xb2d098) == 1 and sched.consume() == stock, 'refresh rollback mismatch')
    print('Stock scheduler fragments: idle, inactive, pending 1 -> 0, 512 -> 573 -> 512; three unrelated calls stubbed')


def replay(image, snapshot, params):
    data, aux = baseline(snapshot)
    prefix = ['wsl', '-d', 'Ubuntu', '--'] if os.name == 'nt' else []
    code = subprocess.check_output(prefix + ['bash', 'build-lcd-replay.sh'], cwd=TESTS)
    cp = Replay(image, code, data, aux)
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / 'fixture.exe'
        subprocess.run([os.getenv('CC', 'gcc'), '-std=c11', '-O2', 'test_lcdcal_output.c',
                        '-lm', '-o', str(exe)], cwd=TESTS, check=True)
        def convert(values):
            return subprocess.check_output([str(exe), '--fixture'], input=data+pack('<8b', *values))
        target = convert(params)
        require(convert([0]*8) == data, 'neutral transform is not exact')
    stock = cp.dispatch()
    require(expected_page(stock, data) == stock, 'original output mismatch')
    if data[:2] == pack('<H', 512):
        schedule_trial(image, cp, stock)
    require(cp.dispatch(target, output=0) == stock, 'output 0 modified register page')
    require(cp.dispatch(target, hdmi=1) == cp.dispatch(target, scene=3) == stock, 'unsafe route')
    for scene in (1, 2):
        adjusted = cp.dispatch(target, scene)
        require(adjusted == expected_page(stock, target), 'register mismatch')
        require(cp.dispatch(target, scene) == adjusted, 'compounded transform')
        # Route loss must remove a *previously applied* correction on the
        # next stock dispatch, not just leave an already-neutral page alone.
        for veto in ({'recording': 1}, {'private': 0}, {'epoch': 3}, {'hdmi': 1}):
            require(cp.dispatch(target, scene, **veto) == stock, f'stale adjustment: {veto}')
            require(cp.dispatch(target, scene) == adjusted, 'lost valid correction')
        require(cp.dispatch() == stock, 'stock refresh did not restore every byte')
    changed = sum(a != b for a, b in zip(unpack('<156H', data), unpack('<156H', target)))
    print('Offline CP replay only; input:', snapshot['ap_view']['candidate'] if snapshot else 'synthetic')
    print('Two simulated routes: matrix[0]', unpack_from('<H', data)[0], '->',
          unpack_from('<H', target)[0], '->', unpack_from('<H', data)[0],
          f'; changed {changed}/156; full 4096-byte mock register page restored')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cp', type=Path)
    parser.add_argument('--analysis', type=Path, help='cross-check CP manifest, TSVs and SQLite call edges')
    parser.add_argument('--snapshot', action='store_true', help='read lcd_read_sdb --view --curves JSON from stdin')
    tuning = parser.add_mutually_exclusive_group()
    tuning.add_argument('--params', nargs=8, type=int, choices=range(-7, 8), default=[0,0,0,0,0,1,0,0])
    tuning.add_argument('--profile', type=Path, help='LCDCal v1 preset, instead of --params')
    args = parser.parse_args()
    if args.profile:
        profile = json.loads(args.profile.read_text(encoding='utf8'))
        if (not isinstance(profile, dict) or set(profile) != {'version', 'lcd'} or
                type(profile['version']) is not int or profile['version'] != 1 or
                not isinstance(profile['lcd'], list) or len(profile['lcd']) != 8 or
                any(type(x) is not int or not -7 <= x <= 7 for x in profile['lcd'])):
            parser.error('expected LCDCal v1 preset with eight integer steps in -7..7')
        args.params = profile['lcd']
    image = args.cp.read_bytes()
    if args.analysis:
        verify_analysis(image, args.analysis)
    replay(image, json.load(sys.stdin) if args.snapshot else None, args.params)
