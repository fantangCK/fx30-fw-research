"""Offline miniature AP model tables. No camera or firmware required."""
import struct
import unittest

import photo_ap_static as ap


class ModelTest(unittest.TestCase):
    def setUp(self):
        self.data = b'foo\0gap\0bar\0'
        self.names = b''.join(struct.pack('<IIQQ', i, i, 4, 4*i) for i in range(3))
        self.relas = [(ap.NAMES + 24*i + 16, 1027, 4*i) for i in range(3)]
        self.desc = b''.join(struct.pack('<II16xQQ', i, i, i*20, 8) for i in (0, 2))

    def test_sparse(self):
        rows = ap.decode(self.data, self.names, self.desc, self.relas)
        self.assertEqual(rows[1], ('gap', None))
        self.assertEqual(rows[2], ('bar', (ap.CELLS + 40, 8)))

    def test_bad_relocation(self):
        with self.assertRaises(ValueError):
            ap.decode(self.data, self.names, self.desc, self.relas[1:])

    def test_missing_string_terminator(self):
        with self.assertRaises(ValueError):
            ap.decode(self.data[:-1], self.names, self.desc, self.relas)

    def test_repeated_or_mismatched_descriptor(self):
        for invalid in (self.desc * 2, struct.pack('<II16xQQ', 2, 1, 40, 8)):
            with self.assertRaises(ValueError):
                ap.decode(self.data, self.names, invalid, self.relas)

    def test_foreign_image(self):
        with self.assertRaisesRegex(ValueError, 'stock FX30'):
            ap.audit(self.data)


if __name__ == '__main__':
    unittest.main()
