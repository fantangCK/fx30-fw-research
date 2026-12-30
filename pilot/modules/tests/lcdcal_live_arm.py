"""Offline services connecting the production AArch64 worker to CP Thumb fragments."""
from pathlib import Path
from struct import pack
import sys
from unicorn.arm64_const import UC_ARM64_REG_X0 as X0

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
from lcd_cp_replay import Replay, Scheduler, SOURCE, BASE, baseline, expected_page
from lcd_read_sdb import VIEW_FIELDS
from lcd_ap_replay import stock_app, TOP


class LiveFixture:
    def __init__(self, image):
        self.image = image
        data, aux = baseline(None)
        # No filter: all transformations must come from the actual DSO.
        self.cp = Replay(image, b'\x00\xde', data, aux)
        self.scheduler = Scheduler(image, self.cp)
        self.stock = self.cp.dispatch()
        self.reference = b'FX30LV01'+data+pack('<9H3B', *aux)
        self.files = {'lcd_a.json': b'{"version":1,"lcd":[0,0,0,0,0,6,0,0]}'}
        self.workers, self.patches = [], []
        self.ms = self.reads = self.open_menu = 0
        self.app = stock_app()
        self.ap = {0x832097c: pack('<I', 1), 0x83219fc: pack('<I', 2),
                   0x8230d84: bytes(1), 0x8230d8c: bytes(4), 0x8230d34: bytes(1)}
        for cell, value in zip((0x8322c18, 0x8322c28, 0x8364da4, 0x8364db4), (0, 0, 1, 1)):
            self.ap[cell] = pack('<I', value)
        self.set_view(2, 0)

    def set_view(self, mode, sid):
        self.ap[TOP] = pack('<II', sid, sid)
        self.extra = 2 if mode == 3 else 0
        values = {2: 3, 4: 1, 5: 1, 0x142: mode, 0xd22: 1}
        if mode == 4:
            values.update({1:2, 3:1, 4:0, 5:2, 9:1, 0x12c:1, 0x249:1, 0x25b:1, 0x25f:1})
        for key, _, cell, _, _ in VIEW_FIELDS:
            self.ap[cell] = pack('<I', values.get(key, 0))

    def service(self, name, uc, string):
        a, b, c, d, e = (uc.reg_read(X0+i) for i in range(5))
        sched, cp = self.scheduler, self.cp
        if name == 'files':
            data = self.files.get(string(b))
            if not data:
                return -8
            assert len(data) <= d
            uc.mem_write(c, data)
            uc.mem_write(e, pack('<Q', len(data)))
        elif name in ('__snprintf_chk', 'snprintf'):
            first = 5 if name == '__snprintf_chk' else 3
            fmt = string(uc.reg_read(X0+first-1))
            assert fmt in ('%d -> %d', '%d / 156')
            args = tuple(uc.reg_read(X0+first+i) for i in range(fmt.count('%d')))
            text = (fmt % args).encode('ascii')
            assert len(text) < b
            uc.mem_write(a, text+b'\0')
            return len(text)
        elif name == 'fopen':
            assert string(a) == '/proc/self/maps'
            self.maps = [b'10000000-20000000 r-xp 00000000 00:00 1 /usr/lib/appFw.so\n\0']
            return 1
        elif name == 'fgets':
            if self.maps:
                uc.mem_write(a, self.maps.pop())
                return a
        elif name in ('strstr', 'strchr', 'memchr'):
            value = bytes(uc.mem_read(a, c)) if name == 'memchr' else string(a).encode()
            i = value.find(string(b).encode() if name == 'strstr' else bytes([b]))
            return 0 if i < 0 else a+i
        elif name == 'strspn':
            return len(string(a))-len(string(a).lstrip(string(b)))
        elif name in ('strcmp', 'strncmp'):
            n = c if name == 'strncmp' else 80
            return int(string(a)[:n] != string(b)[:n])
        elif name == 'pthread_create':
            self.workers.append(c)
            uc.mem_write(a, pack('<Q', 1))
        elif name in ('fclose', 'pthread_detach'):
            pass
        elif name == 'clock_gettime':
            assert a == 7
            uc.mem_write(b, pack('<2q', self.ms//1000, (self.ms%1000)*1000000))
        elif name == 'usleep':
            self.ms += a//1000
            if sched.u.mem_read(sched.pending, 4) == pack('<I', 1):
                sched.consume()
        elif name == 'pilot_fx30_lcd_menu_v1':
            return self.open_menu
        elif name == 'pilot_fx30_lcd_updates_v1':
            return self.ms//50
        elif name == 'ap_read':
            off = a-0x10000000
            if off in self.ap:
                data = self.ap[off]
            elif off < 0x3d00000:
                data = self.app[off:off+c]  # original RX instructions
            else:
                assert 0x4a48000 <= off < 0x4a70000 and c == 40
                data = self.app[off-0x10000:off-0x10000+c]  # original RW descriptors
            assert len(data) == c
            uc.mem_write(b, data)
        elif name == 'cp_read':
            self.reads += 1
            if a < 0x1180000:
                data = self.image[a-BASE:a-BASE+c]
            elif a in (sched.route, sched.pending):
                data = sched.u.mem_read(a, c)
            elif a == 0x1d9a708:
                data = pack('<I', self.extra)
            elif a in (0x16160b4, 0x1616254):
                data = bytes(4)
            elif a == 0x1d69b78:
                data = pack('<4I', 48, 48, 1, 1)
            elif a == 0x1d9a344:
                data = pack('<2I', 100, 0)
            else:
                data = cp.u.mem_read(a, c)
            assert len(data) == c
            uc.mem_write(b, bytes(data))
        elif name == 'cp_patch':
            assert a in (SOURCE+0x54d4, sched.pending) and d == 4
            dest = sched.u if a == sched.pending else cp.u
            assert dest.mem_read(a, 4) == uc.mem_read(b, 4)
            value = bytes(uc.mem_read(c, 4))
            self.patches.append((a, value))
            dest.mem_write(a, value)
            if dest is cp.u:
                cp.data = value + cp.data[4:]
        else:
            raise AssertionError(name)
        return 0

    def exercise(self, u, rows, ptr, string, call, select):
        page = ptr(rows+56+16)
        assert string(ptr(page)) == 'Check Still View'

        def status():
            select(page, 2, 0)
            return string(ptr(page+112+32))

        select(page, 1, 0)
        assert not self.workers
        select(page, 1, 1)
        assert not self.workers and status() == 'Need LCD base'
        self.files['lcd_live.bin'] = self.reference
        select(page, 1, 1)
        assert not self.workers and status() == 'Check LV first'
        photo = ptr(rows+112+16)
        assert string(ptr(photo)) == 'Check Single Photo'
        assert string(ptr(page+4*56)) == 'Check Movie View'
        scope = ptr(page+5*56+16)
        assert scope == ptr(photo+3*56+16) and string(ptr(scope)) == 'Last Scene Sample'

        def sample(scene):
            before = self.reads, len(self.patches)
            select(scope, 0, 0)
            text = [string(ptr(scope+i*56+32)) for i in range(5)]
            assert text[0] == scene, text
            if scene == 'No sample':
                assert text[2:] == ['--']*3
            else:
                assert text[2] == '512 -> 573' and text[4] == '1 / 156', text
            assert before == (self.reads, len(self.patches))

        sample('No sample')
        self.set_view(4, 0x20)
        self.open_menu = 1
        select(photo, 0, 0)
        call(self.workers.pop(), 0)
        assert status() == 'View not seen' and not self.reads and not self.patches
        self.open_menu = 0
        for sid in (0x20, 0x23, 0x25):
            self.set_view(4, sid)
            select(photo, 0, 0)
            call(self.workers.pop(), 0)
            select(photo, 1, 0)
            assert string(ptr(photo+56+32)) == 'Single photo seen' and not self.patches
            sample(f'Photo {sid:02x}')
        self.set_view(3, 0)
        select(page, 4, 0)
        call(self.workers.pop(), 0)
        assert status() == 'Movie LV seen' and not self.patches
        sample('Movie 00')
        select(page, 1, 1)
        assert not self.workers and status() == 'Check LV first'
        self.set_view(2, 0)
        select(page, 0, 0)
        call(self.workers.pop(), 0)
        assert status() == 'Still LV seen' and not self.patches
        sample('Still 00')
        self.ms += 60001
        select(page, 1, 1)
        assert not self.workers and status() == 'Check LV first'
        sample('No sample')
        select(page, 0, 0)
        call(self.workers.pop(), 0)
        sample('Still 00')
        select(page, 1, 1)
        assert u.mem_read(page+56+12, 4) == bytes(4)
        select(page, 1, 1)
        assert len(self.workers) == 1
        call(self.workers.pop(), 0)
        assert status() == 'Stock requested', status()
        select(page, 1, 1)
        assert not self.workers and status() == 'Check LV first'
        refresh = (self.scheduler.pending, pack('<I', 1))
        assert self.patches == [(SOURCE+0x54d4, pack('<I', 573)), refresh,
                                (SOURCE+0x54d4, pack('<I', 512)), refresh]
        assert self.scheduler.pages == [expected_page(self.stock, pack('<H', 573)+self.cp.data[2:]), self.stock]
        assert self.cp.data == self.reference[8:320] and self.ms >= 3200
        print('OK scene samples: all five labels, 1/156, no extra CP read or patch, expired trial refused')
        print('OK stock AP code + descriptors: 3 photo pages and movie LV read-only, no trial authorization')
        print('OK AArch64 live menu -> DSO worker -> Thumb scheduler/gather/push: missing base refused, probe, 512 -> 573 -> 512, 4096 bytes restored')
