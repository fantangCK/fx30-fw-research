"""Exercise the UPM reports with synthetic files only."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

import upm


class UpmTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def report(self, *args):
        out = StringIO()
        with redirect_stdout(out):
            upm.main(list(map(str, args)))
        return out.getvalue()

    def test_relocations(self):
        reloc = self.root / 'relocs.txt'
        reloc.write_text('ba54 0 R_AARCH64_CALL26 0 heat_test\nba58 0 R_AARCH64_CALL26 0 other\n')
        module = self.root / 'sample.ko'
        module.write_bytes(bytes(0x2de00 + 0x574) + b'\xff' + bytes(44))
        self.assertEqual(self.report('callers', reloc).strip(), 'ba54 0 R_AARCH64_CALL26 0 heat_test')
        rows = self.report('jumps', module, reloc).splitlines()
        self.assertEqual(len(rows), 45)
        self.assertEqual(rows[0], 'idx  1 code=0x01 stub=0xba54 -> heat_test')
        self.assertTrue(rows[-1].endswith('-> other'))

    def test_log_range_is_inclusive_and_hexadecimal(self):
        data = self.root / 'table.bin'
        data.write_bytes(b'x' + b''.join(struct.pack('<64sII', name, 0x80000000, 7)
                                         for name in (b'first', b'second', b'third')))
        result = self.report('logs', data, '49', '49')
        self.assertIn('phase=0x1 count=3', result)
        self.assertIn('second', result)
        self.assertNotIn('first', result)
        self.assertNotIn('third', result)
