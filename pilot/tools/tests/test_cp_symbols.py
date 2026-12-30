"""Offline tests; FX30_CP_DIR locates CP; FX30_CP_ACQUISITION and FX30_CP_ANALYSIS override sibling inputs."""
import base64
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import sqlite3
import struct
import unittest

import cp_image as image
import cp_symbols as symbols
import cp_symbols_calls as calls
import cp_symbols_tables as tables


class AcquisitionTest(unittest.TestCase):
    def test_blocks(self):
        for length in (1, 48, 96, 97, 193):
            data = bytes(range(length))
            lines = [base64.b64encode(data[i:i+48])+b'\n' for i in range(0, length, 48)]
            steps = []
            def shell(cmd):
                lo, hi = map(int, cmd.split("'")[1].split('p;')[0].split(','))
                self.assertTrue(cmd.endswith(f';{hi}q\''))
                steps.append(('read', lo, hi))
                return b''.join(lines[lo-1:hi])
            with redirect_stdout(io.StringIO()):
                output = image.read_blocks(shell, lambda: steps.append('guard'), size=length, lines=2)
            self.assertEqual(output, data)
            self.assertEqual(steps[::2], ['guard']*((length+95)//96))

    def test_stop_before_or_during_transfer(self):
        def busy():
            raise RuntimeError('busy')
        with self.assertRaisesRegex(RuntimeError, 'busy'):
            image.read_blocks(lambda _: self.fail('read while busy'), busy)
        for block in (b'', b'AA==', b'ERR invalid', b'AAAA'):
            with self.assertRaises(ValueError):
                image.read_blocks(lambda _: block, lambda: None, size=2)

    def test_unknown_image(self):
        with self.assertRaises(ValueError):
            symbols.compare(b'\x7fELF')

    def test_no_fake_tables(self):
        fake = b'\0'*2048 + b''.join(struct.pack('<II', 0x7ffff800, 1) for _ in range(128))
        self.assertFalse(list(tables._exidx(fake)))
        self.assertEqual(tables._prel(0x4000, 0x7ffff800), 0x3800)
        self.assertEqual(tables._prel(0x4000, 4), 0x4004)

    def test_tagged_thumb_over_ambiguous_arm_push(self):
        code = bytes.fromhex('82b02de9f04182b0') + bytes(32)
        roots, _ = calls._seeds(code, bytearray(len(code)), [(image.BASE+1, 'vslot')])
        self.assertIn((0, calls.THUMB), roots)
        self.assertNotIn((0, calls.ARM), roots)
        with self.assertRaises(ValueError):
            calls._seeds(code, bytearray(len(code)), [(image.BASE, 'handler'), (image.BASE+1, 'vslot')])


@unittest.skipUnless(os.environ.get('FX30_CP_DIR'), 'requires private on-device capture')
class DeviceIndexTest(unittest.TestCase):
    def test_saved_evidence(self):
        root = Path(os.environ['FX30_CP_DIR']).resolve()
        data = (root/'cpapp-b.bin').read_bytes()
        source = json.loads(Path(os.environ.get('FX30_CP_ACQUISITION', root/'acquisition.json')).read_text())
        out = Path(os.environ.get('FX30_CP_ANALYSIS', root/'analysis'))
        info = json.loads((out/'manifest.json').read_text())
        self.assertEqual(image.identity(data), info['image'])
        for key in ('device_before', 'device_after', 'sha256'):
            self.assertEqual(source[key], image.sha(data))
        self.assertEqual(symbols.compare(data), info['comparison'])
        for file, digest in info['sha256'].items():
            self.assertEqual(image.sha((out/file).read_bytes()), digest, file)
        db = sqlite3.connect((out/'symbols.sqlite3').as_uri()+'?mode=ro', uri=True)
        self.addCleanup(db.close)
        self.assertEqual(db.execute('PRAGMA integrity_check').fetchall(), [('ok',)])
        self.assertEqual(db.execute('SELECT entries FROM tables_exidx_ranges ORDER BY table_va').fetchall(),
                         [('35049',), ('168',)])
        self.assertEqual(db.execute('SELECT count(*) FROM function_index GROUP BY va HAVING count(*) > 1').fetchall(), [])
        for va, raw in db.execute('SELECT site_va,bytes_hex FROM calls_xrefs'):
            i = int(va, 16)-image.BASE
            self.assertEqual(data[i:i+4].hex(), raw, va)
        for va, ptr in db.execute('SELECT slot_va,raw_ptr FROM rtti_slots UNION ALL SELECT slot_va,raw_ptr FROM tables_functions UNION ALL SELECT slot_va,raw_ptr FROM tables_named'):
            self.assertEqual(struct.unpack_from('<I', data, int(va,16)-image.BASE)[0], int(ptr,16))
        from photo_cp_static import CALLS, FLOW
        edges = {(int(x,16), int(y,16)) for x,y in db.execute('SELECT site_va,target_va FROM calls_xrefs')}
        for group in [*CALLS.values(), FLOW['bl'], FLOW['blx']]:
            self.assertFalse(set(group)-edges)
        self.assertFalse(set(FLOW['b.w']) & edges)


if __name__ == '__main__':
    unittest.main()
