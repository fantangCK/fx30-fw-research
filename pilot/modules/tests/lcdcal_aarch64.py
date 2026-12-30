"""Smoke-test built FX30 LCDCal DSOs offline with Unicorn 2 + pyelftools.

Execute module init and the registered menu callbacks, mocking only imported
services (including Canvas). The C host fixture tests the actual Sprite path.
This is a deliberately partial loader for these two trusted local builds.
"""
from pathlib import Path
import math
from struct import pack, unpack, iter_unpack
import sys
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_X0 as X0, UC_ARM64_REG_D0 as D0,
                                UC_ARM64_REG_SP, UC_ARM64_REG_LR, UC_ARM64_REG_PC)

BASE, STUB, API, END = 0x100000, 0x200000, 0x210000, 0x220000


def simulate(path, image=None):
    lab = None
    if image:
        from lcdcal_live_arm import LiveFixture
        lab = LiveFixture(image)
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(BASE, 0x20000)
    u.mem_map(STUB, 0x21000)
    services, frames = {}, []
    rows = 0
    destroyed = False

    def stub(name):
        idx = services.setdefault(name, STUB+4*len(services))
        u.mem_write(idx, pack('<I', 0xd65f03c0))  # ret
        return idx

    def ptr(addr):
        return unpack('<Q', u.mem_read(addr, 8))[0]

    def string(addr):
        return bytes(u.mem_read(addr, 80)).split(b'\0', 1)[0].decode()

    with path.open('rb') as fp:
        elf = ELFFile(fp)
        assert elf['e_machine'] == 'EM_AARCH64' and elf['e_type'] == 'ET_DYN'
        for segment in elf.iter_segments('PT_LOAD'):
            u.mem_write(BASE+segment['p_vaddr'], segment.data())
        dyn = elf.get_section_by_name('.dynsym')
        init = BASE+dyn.get_symbol_by_name('pilot_module_init')[0]['st_value']
        for section in ('.rela.dyn', '.rela.plt'):
            for r in elf.get_section_by_name(section).iter_relocations():
                kind = r['r_info_type']
                if kind == 1027:  # RELATIVE
                    value = BASE+r['r_addend']
                elif kind in (1025, 1026):  # GLOB_DAT / JUMP_SLOT
                    sym = dyn.get_symbol(r['r_info_sym'])
                    value = BASE+sym['st_value'] if sym['st_value'] else stub(sym.name)
                elif kind == 1031:  # Unused Canvas TLS; fail if invoked.
                    continue
                else:
                    raise ValueError(f'unhandled relocation {kind}')
                u.mem_write(BASE+r['r_offset'], pack('<Q', value))

    def service(uc, address, size, data):
        nonlocal rows, destroyed
        name = next(k for k, v in services.items() if v == address)
        a, b, c = (uc.reg_read(X0+i) for i in range(3))
        result = 0
        if name == 'dlsym':
            result = stub(string(b))
        elif name == 'pilot_ui_register_options_v1':
            assert string(a) == path.name and c == 7 and not rows
            rows = b
        elif name == 'missing':
            result = -8  # PILOT_STATUS_NOT_FOUND
        elif name == 'pilot_shared_canvas_v1':
            result = API+0x200
        elif name == 'create':
            uc.mem_write(a, pack('<Q', 17))
        elif name in ('pilot_fx30_canvas_static_v1', 'destroy'):
            assert a == 17
            if name == 'destroy':
                assert not destroyed
                destroyed = True
            result = int(name != 'destroy')
        elif name == 'pilot_fx30_canvas_rects_v1':
            assert a == 17 and 0 < c <= 74
            frames.append(list(iter_unpack('<4H4B', uc.mem_read(b, c*12))))
        elif name in ('memcpy', '__memcpy_chk'):
            uc.mem_write(a, bytes(uc.mem_read(b, c)))
            result = a
        elif name in ('memset', '__memset_chk'):
            uc.mem_write(a, bytes([b & 255])*c)
            result = a
        elif name == 'memcmp':
            result = int(uc.mem_read(a, c) != uc.mem_read(b, c))
        elif name in ('pow', 'exp2'):
            x, y = (unpack('<d', pack('<Q', uc.reg_read(D0+i)))[0] for i in range(2))
            z = math.pow(x, y) if name == 'pow' else math.exp2(x)
            uc.reg_write(D0, unpack('<Q', pack('<d', z))[0])
        elif lab:
            result = lab.service(name, uc, string)
        else:
            raise AssertionError(f'unexpected service: {name}')
        uc.reg_write(X0, result)

    u.hook_add(UC_HOOK_CODE, service, begin=STUB, end=STUB+4095)
    u.mem_write(API, pack('<II', 2, 88))
    u.mem_write(API+48, pack('<Q', API+0x100))
    u.mem_write(API+0x100, pack('<I36xQ', 64, stub('missing')))
    u.mem_write(API+0x200, pack('<Q24xQ', stub('create'), stub('destroy')))

    if lab:
        u.mem_write(API+8, pack('<I', 36))
        u.mem_write(API+24, pack('<Q', stub('ap_read')))
        u.mem_write(API+72, pack('<Q', API+0x300))
        u.mem_write(API+0x100+40, pack('<Q', stub('files')))
        u.mem_write(API+0x300, pack('<I4xQ8xQ', 32, stub('cp_read'), stub('cp_patch')))

    def call(entry, arg):
        u.reg_write(UC_ARM64_REG_SP, END)
        u.reg_write(UC_ARM64_REG_LR, END)
        u.reg_write(X0, arg)
        u.reg_write(X0+1, 0)
        u.emu_start(entry, END, count=500000)
        assert u.reg_read(UC_ARM64_REG_PC) == END and u.reg_read(UC_ARM64_REG_SP) == END

    def select(page, idx, value):
        opt = page+56*idx
        u.mem_write(opt+12, pack('<i', value))
        call(ptr(opt+40), opt)

    call(init, API)
    assert not u.reg_read(X0) and rows and not frames
    if lab:
        lab.exercise(u, rows, ptr, string, call, select)
        assert not frames
    chart, tune = (ptr(rows+56*i+16) for i in (3, 4))
    assert string(ptr(chart+6*56)) == 'Full Screen Chart'
    select(tune, 5, 13)  # Red +6
    select(chart, 2, 2)  # Split
    select(chart, 6, 1)
    select(chart, 0, 1)
    assert len(frames) == 1 and len(frames[0]) == 49
    assert frames[0][1][4:] == (115, 82, 68, 255)
    assert frames[0][2][4:] == (129, 82, 68, 255)
    for index, count in ((3, 33), (4, 7), (5, 3)):
        select(chart, index, 2 if index == 5 else 1)
        rects = frames[-1][1:]
        assert len(rects)+1 == count and sum(r[2] for r in rects) == 640
        assert all(r[1] == 0 and r[3] == 480 and r[7] == 255 for r in rects)
        assert all(a[0]+a[2] == b[0] for a, b in zip(rects, rects[1:]))
    assert not destroyed
    select(chart, 0, 0)
    assert destroyed
    print('OK AArch64:', path, 'init, red +6, split, gray, RGB, solid, close')
    return frames


if __name__ == '__main__':
    root = Path(sys.argv[1])
    image = Path(sys.argv[2]).read_bytes() if len(sys.argv) > 2 else None
    standalone = simulate(root/'standalone/pilot_lcdcal.so', image)
    embedded = simulate(root/'embedded/pilot_canvas.so', image)
    assert standalone == embedded
