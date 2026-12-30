"""Cross-check LCD display evidence against the stock FX30 6.01 AP+CP index.

Replay the original top-layer lookup and publication with synthetic presenter
objects. No SDB, hardware, QEMU guest, or writable firmware mappings.
"""
import argparse
from contextlib import closing
import hashlib
import json
from pathlib import Path
import sqlite3
from struct import pack, unpack_from

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE, UC_PROT_READ, UC_PROT_EXEC, UC_PROT_WRITE
from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X19, UC_ARM64_REG_X29, UC_ARM64_REG_LR, UC_ARM64_REG_PC
import local_paths
from lcd_read_sdb import AP_CODE, AP_HASH, DISPLAY_FIELDS, SCREENS, VIEW_FIELDS, verify, verify_view_fields

ROOT = Path(__file__).resolve().parents[2]
APP = ROOT / 'qemu/output/dbg15/lib/appFw.so'
INDEX = local_paths.checked('analysis', 'ap', 'fx30_601')
APP_SHA = '72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883'
CP_SHA = '2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247'
TOP = 0x83694b0


def require(ok, message):
    if not ok:
        raise ValueError(message)


def stock_app(path=APP):
    image = path.read_bytes()
    require(hashlib.sha256(image).hexdigest() == APP_SHA, 'expected unmodified FX30 6.01 appFw.so')
    verify(lambda a, n: image[a:a+n], AP_CODE, AP_HASH)
    return image


def check_index(db, image):
    obj, = db.execute('SELECT obj FROM objects WHERE path=? AND sha256=?', ('usr/lib/appFw.so', APP_SHA)).fetchone()
    require(db.execute('SELECT sha256 FROM objects WHERE path=?', ('cp/cpapp-b.bin',)).fetchone() == (CP_SHA,), 'stock CP mismatch')
    loads = db.execute('SELECT va,off,filesz FROM loads WHERE obj=?', (obj,)).fetchall()

    def offset(va, size=8):
        off, = [p+va-v for v, p, n in loads if v <= va and va+size <= v+n]
        return off

    def read(va, n):
        off = offset(va, n)
        return image[off:off+n]

    verify_view_fields(read)
    fields = [(key, 0, desc, cell, 4, name) for key, desc, cell, _, name in VIEW_FIELDS]
    for key, kind, _, cell, size, name in (*fields, *DISPLAY_FIELDS):
        actual = db.execute('SELECT kind,cell_va,width,name FROM model_settings WHERE obj=? AND id=?', (obj, key))
        require(actual.fetchall() == [(kind, cell, size, name)], f'wrong model: {name}')
    calls = {0x2191ad0: 0x2947724, 0x2191ad8: 0x2947738, 0x2191ae8: 0x21736f4,
             0x2191b04: 0x2f71754, 0x2191b18: 0x275a768, 0x2d8c384: 0x2dcfc64,
             0x2dcfc8c: 0x2dea374, 0x2dd054c: 0x2debb54, 0x2dd068c: 0x2debf4c}
    for site, target in calls.items():
        actual = db.execute('SELECT target_off,method FROM calls_xrefs WHERE obj=? AND site_off=?', (obj, site))
        opcode, = unpack_from('<I', image, site)
        require(actual.fetchall() == [(target, 'BL')] and opcode == 0x94000000 | (((target-site)//4) & 0x3ffffff),
                f'wrong call at {site:#x}')
    for entry, name in [(0x21912a4, 'presenter_controller_manager::process_event'),
                        (0x2d8c21c, 'model::sequence_set_lcd_brightness::run'),
                        (0x2dea374, 'infra_wrapper_bb::detail::vdf_set_disp_brightness_lcd')]:
        require(db.execute('SELECT 1 FROM names_candidates WHERE obj=? AND entry_off=? AND candidate=?',
                           (obj, entry, name)).fetchone(), f'missing AP evidence: {name}')
    pages = {}
    for sid, stem, pf, cf, table, _, rtti, _, _ in SCREENS:
        row = read(0x3d37850 + sid*0x58, 0x58)
        require(unpack_from('<QQ', row) == (pf, cf) and unpack_from('<I', row, 32) == (sid,), 'page mismatch')
        for idx in (2, 3):
            slot = table + idx*8
            method = db.execute('SELECT type_off,slot_off,target_off FROM virtual_methods WHERE obj=? AND class_name=? AND idx=?',
                                (obj, stem+'_presenter', idx)).fetchall()
            target, = unpack_from('<Q', read(slot, 8))
            relocation = db.execute('SELECT off,addend FROM relocations WHERE obj=? AND site=? AND type=1027', (obj, slot))
            require(method == [(offset(rtti), offset(slot), target)] and relocation.fetchall() == [(offset(slot), target)],
                    f'vtable mismatch: {stem} slot {idx}')
            if idx == 2 and sid == 0:
                require((slot, target) == (0x440d430, 0x20ae024), 'not the LCD update hook')
            if idx == 3:
                require(read(target, 8) == pack('<II', 0xb9401800, 0xd65f03c0), 'not a presenter ID getter')
                pages[sid] = table, target
    for site, target in [(0xb0f2e4,0xb2d0ac), (0xb2d0ce,0x4fb230), (0x4fb2fa,0xb1af94), (0x4fb30a,0xb1c228)]:
        edges = db.execute("SELECT target_va FROM cp_calls_xrefs WHERE site_va=? AND method='flow' AND mnemonic='bl'",
                           (f'{site:#010x}',)).fetchall()
        require(edges == [(f'{target:#010x}',)], f'CP edge mismatch {site:#x}')
    print('Stock symbols: 26 typed descriptors, 9 AP calls, 8 virtual slots + relocations, 4 CP calls verified')
    return pages


def publish(image, pages):
    # Run stock code at link VAs. Only the notification helper is stubbed.
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    manager, frame, presenters = 0x100000, 0x101000, 0x102000
    u.mem_map(manager, 0x3000, UC_PROT_READ | UC_PROT_WRITE)
    u.mem_map(TOP & ~4095, 4096, UC_PROT_READ | UC_PROT_WRITE)
    for page in {a & ~4095 for a in (0x2191ad0, 0x21736f4, 0x2947724, 0x2f71754, *(x[1] for x in pages.values()))}:
        u.mem_map(page, 4096, UC_PROT_READ | UC_PROT_EXEC)
        u.mem_write(page, image[page:page+4096])
    for page in {table & ~4095 for table, _ in pages.values()}:
        u.mem_map(page, 4096, UC_PROT_READ)
    for table, getter in pages.values():
        u.mem_write(table+24, pack('<Q', getter))

    def notify(uc, address, size, user):
        args = [uc.reg_read(UC_ARM64_REG_X0+i) for i in range(5)]
        require(args == [0, 0x101b, TOP+4, frame+0x78, 4], 'unexpected notification ABI')
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_LR))

    u.hook_add(UC_HOOK_CODE, notify, begin=0x2f71754, end=0x2f71754)
    for stack, expected in [({}, 0x407), ({0:0}, 0), ({2:0,3:0x20}, 0x20), ({3:0,4:0x23}, 0x23),
                            ({5:0x25,4:0x23}, 0x25), ({5:0,0:0x20}, 0)]:
        u.mem_write(manager+0x280, bytes(48))
        for layer, sid in stack.items():
            ptr = presenters + layer*64
            u.mem_write(manager+0x280+8*layer, pack('<Q', ptr))
            u.mem_write(ptr, pack('<Q16xI', pages[sid][0], sid))
        u.mem_write(TOP, b'\xff'*8)
        u.reg_write(UC_ARM64_REG_X19, manager)
        u.reg_write(UC_ARM64_REG_X29, frame)
        u.emu_start(0x2191ad0, 0x2191b14, count=120)
        require(u.reg_read(UC_ARM64_REG_PC) == 0x2191b14 and u.mem_read(TOP, 8) == pack('<II', expected, expected),
                f'wrong top layer for {stack}')
    print('AP fragments: 6 synthetic layer stacks -> paired top IDs; empty=0x407, LV=0, still=0x20/23/25')


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--app', type=Path, default=APP)
    cli.add_argument('--analysis', type=Path, default=INDEX)
    args = cli.parse_args()
    data = stock_app(args.app)
    db_path = args.analysis / 'symbols.sqlite3'
    manifest = json.loads((args.analysis/'manifest.json').read_text(encoding='utf8'))
    with db_path.open('rb') as fh:
        require(hashlib.file_digest(fh, 'sha256').hexdigest() == manifest['sha256'][db_path.name], 'stock index mismatch')
    with closing(sqlite3.connect(db_path.resolve().as_uri()+'?mode=ro&immutable=1', uri=True)) as db:
        publish(data, check_index(db, data))
