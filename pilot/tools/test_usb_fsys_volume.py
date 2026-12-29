"""Synthetic FX30 6.01 layouts only; no firmware, hardware or disk fixtures."""
import contextlib
import io
import json
from pathlib import Path
import stat
import struct
import unittest
from unittest.mock import patch

if __package__:
    from . import usb_fsys_volume as volume
else:
    import usb_fsys_volume as volume


def sample(ns, index=0, fs=4, sector=4096):
    name = 'sd' + 'abcd'[index]
    ptrs = bytearray(512)
    struct.pack_into('<Q', ptrs, 8 * 22, 0x2000000)  # W
    struct.pack_into('<Q', ptrs, 0xd0 + 8 * (26 + index), 0x2000000)
    drive = bytearray(0x88)
    struct.pack_into('<HH4I', drive, 0, 0, 19, 8192, 2, 3, 4)
    struct.pack_into('<QH', drive, 0x18, 2**40, 9)
    drive[0x22:0x62] = bytes(range(64))
    struct.pack_into('<IH', drive, 0x64, 1234, fs)
    struct.pack_into('<3IB', drive, 0x6c, 11, 12, 13, 1)
    space = bytearray(0x34)
    struct.pack_into('<9I', space, 0, 100000, 90000, 4, 5, 6, 7, sector, 8, 32)
    return dict(session='synthetic', sample_ns=ns, letter='W', external_letter='W',
                g_fsys_hex=ptrs.hex(), drive_ptr=0x2000000, fsys_base=0x1000000,
                row_ptr=0x10b3a50 + 40 * index, row_data_ptr=0x1500000, p_ptr=0x1500018,
                open_name='/dev/' + name, mount_name='/dev/' + name, device_id=26 + index,
                mutex_id=8, filesystem_type=fs, p_status=0, p_total_sector=1048576,
                drive_info_hex=drive.hex(), free_space_hex=space.hex(),
                block=dict(name=name, dev=f'8:{16*index}', inode=9876, transport='uas',
                           sysfs_path='/sys/devices/platform/usb1/1-2/1-2:1.0/host0/block/' + name,
                           size_512=8388608, logical=sector, physical=4096, ro=0))


def set_raw(s, key, offset, fmt, value):
    raw = bytearray.fromhex(s[key])
    struct.pack_into('<' + fmt, raw, offset, value)
    s[key] = raw.hex()


class VolumeTests(unittest.TestCase):
    def rejected(self, s, reason):
        # Identical defect in both samples must fail even without any change.
        result = volume.validate_pair(s, dict(s, sample_ns=s['sample_ns'] + 1))
        self.assertFalse(result['consistent'])
        self.assertIn(reason, ' '.join(result['samples'][0]['issues']))

    def test_offsets_and_units(self):
        result = volume.validate_pair(sample(1), sample(2))
        self.assertTrue(result['consistent'], result)
        r = result['samples'][0]
        self.assertEqual(r['block_bytes'], 2**32)
        self.assertEqual(r['config_id_from_table'], 0xd600)
        d, f = r['drive_info'], r['free_space']
        self.assertEqual((d['type'], d['blockSize'], d['allocationUnit64'], d['speedClass'],
                          d['id_hex'], d['transferRate'], d['filesystem'], d['numOfStream'], d['lfn_byte']),
                         (19, 8192, 2**40, 9, bytes(range(64)).hex(), 1234, 'exFAT', 13, 1))
        self.assertEqual((f['total_bytes'], f['free_bytes'], f['bytesPerDirEnt']),
                         (3276800000, 2949120000, 32))

    def test_four_devices_and_filesystems(self):
        for i, fs in enumerate(('FAT12', 'FAT16', 'FAT32', 'exFAT')):
            a = sample(1, i, i + 1, 512)
            set_raw(a, 'free_space_hex', 0, 'I', (2000, 10000, 100000, 100000)[i])
            set_raw(a, 'free_space_hex', 4, 'I', 0)
            a['block'].update(transport='usb-storage', sysfs_path=(
                '/sys/devices/usb2/2-3/2-3:1.0/2-3.1/2-3.1:1.0/host2/block/' + a['block']['name']))
            result = volume.validate_pair(a, dict(a, sample_ns=2, drive_info_hex=a['drive_info_hex'].upper()))
            self.assertTrue(result['consistent'], result)
            self.assertEqual(result['samples'][0]['drive_info']['filesystem'], fs)
            self.assertEqual(result['samples'][0]['free_space']['free_bytes'], 0)

    def test_pointer_tables_and_aliases(self):
        for offset, value, reason in ((22*8, 0, 'letter ->'), (8, 0x2000000, 'letter ->'),
                                      (0xd0+26*8, 16, 'ID ->'), (0xd0, 0x2000000, 'ID ->')):
            s = sample(1)
            set_raw(s, 'g_fsys_hex', offset, 'Q', value)
            self.rejected(s, reason)
        for key, value, reason in [('device_id', 255, 'ID ->'), ('external_letter', 'X', 'letter'),
                                   ('letter', 'w', 'letter'), ('row_ptr', 8, 'row address'),
                                   ('drive_ptr', 0, 'null'), ('p_ptr', 9, 'unaligned'),
                                   ('row_data_ptr', 8, 'opened row data'), ('mutex_id', 7, 'mutex'),
                                   ('p_total_sector', 0, 'total sector'), ('mount_name', '/dev/sdb', 'names')]:
            self.rejected(dict(sample(1), **{key: value}), reason)

    def test_exact_node(self):
        for name in ('sda1', 'usb_ext0', 'mmca', 'nvme0n1', 'sde', 'sda/'):
            s = sample(1)
            s['open_name'] = s['mount_name'] = '/dev/' + name
            s['block']['name'] = name
            self.rejected(s, 'USB node')

    def test_status_and_unknown_bits(self):
        for bit, label in ((1, 'wp'), (2, 'ro'), (4, 'bbo'), (64, 'nom'), (128, 'fake'),
                           (8, None), (32, None), (0x8000, None)):
            s = sample(1)
            set_raw(s, 'drive_info_hex', 0, 'H', bit)
            s['p_status'] = bit
            self.rejected(s, 'nonzero')
            d = volume.decode_drive_info(bytes.fromhex(s['drive_info_hex']))
            self.assertEqual(d['flags'], [label] if label else [])
            self.assertEqual(d['unknown_bits'], 0 if label else bit)
        self.rejected(dict(sample(1), p_status=2), 'copy mask')
        self.rejected(dict(sample(1), p_status=16), 'nonzero')

    def test_id_and_filesystem(self):
        for fill in (bytes(64), b'\xff' * 64):
            s = sample(1)
            set_raw(s, 'drive_info_hex', 0x22, '64s', fill)
            self.rejected(s, 'ID evidence')
        for fs in (0, 5):
            self.rejected(sample(1, fs=fs), 'filesystemType')
        self.rejected(dict(sample(1), filesystem_type=3), 'filesystemType')

    def test_linux_hub_paths(self):
        for chain in ('2-1/2-1.3/2-1.3:1.0', '2-1/2-1.3/2-1.3.4/2-1.3.4:1.0'):
            s = sample(1)
            s['block']['sysfs_path'] = (f'/sys/devices/platform/usb2/{chain}/host0/'
                                        'target0:0:0/0:0:0:0/block/sda')
            result = volume.validate_pair(s, dict(s, sample_ns=2))
            self.assertTrue(result['consistent'], result['samples'][0]['issues'])

    def test_bad_hub_paths(self):
        for chain in ('2-1/2-1.3', '2-1/2-1.3/2-1:1.0', '2-1/2-2.3/2-2.3:1.0',
                      '2-1/2-1.3.4/2-1.3.4:1.0', '2-1/2-1:1.0/2-2.3/2-2.3:1.0'):
            s = sample(1)
            s['block']['sysfs_path'] = f'/sys/devices/platform/usb2/{chain}/host0/block/sda'
            self.rejected(s, 'ancestry')

    def test_exact_linux_dev(self):
        disks = ('8:0', '8:16', '8:32', '8:48')
        for i, expected in enumerate(disks):
            s = sample(1, i)
            self.assertEqual(s['block']['dev'], expected)
            for dev in disks + ('8:1', '8:17', '8:33', '8:49', '8:64', '9:0', '8:00'):
                if dev != expected:
                    with self.subTest(disk=s['block']['name'], dev=dev):
                        s['block']['dev'] = dev
                        self.rejected(s, 'identity')

    def test_block_evidence(self):
        for key, value, reason in [('ro', 1, 'block ro'), ('dev', '0:0', 'identity'),
                                   ('inode', 0, 'identity'), ('size_512', 1 << 55, 'capacity'),
                                   ('size_512', 3000000, 'exceeds'), ('size_512', 8388609, 'geometry'),
                                   ('physical', 512, 'geometry'), ('physical', 9000, 'geometry'),
                                   ('logical', 0, 'geometry'), ('logical', 512, 'volume geometry'),
                                   ('transport', 'sd', 'ancestry'), ('sysfs_path', '/sys/devices/block/sda', 'ancestry'),
                                   ('sysfs_path', '/sys/devices/usb1/2-2/2-2:1.0/block/sda', 'ancestry'),
                                   ('sysfs_path', '/sys/devices/usb1/1-1/1-1:1.0/block/sdb', 'ancestry')]:
            s = sample(1)
            s['block'][key] = value
            self.rejected(s, reason)

    def test_cluster_bounds(self):
        for offset, value, reason in [(0, 0, 'counts'), (4, 100001, 'counts'), (24, 0, 'geometry'),
                                      (28, 3, 'geometry'), (28, 0, 'geometry'), (28, 1 << 31, 'geometry')]:
            s = sample(1)
            set_raw(s, 'free_space_hex', offset, 'I', value)
            self.rejected(s, reason)
        set_raw(s, 'free_space_hex', 0, 'I', 0xffffffff)
        self.rejected(s, 'overflow')

    def test_stability(self):
        for ns in (1, 2):
            self.assertFalse(volume.validate_pair(sample(2), sample(ns))['consistent'])
        for field, offset in [('drive_info_hex', 0x87), ('free_space_hex', 0x33),
                              ('drive_info_hex', 0x61), ('g_fsys_hex', 0)]:
            b = sample(2)
            set_raw(b, field, offset, 'B', 8)
            report = volume.validate_pair(sample(1), b)
            self.assertFalse(report['consistent'])
            self.assertIn(field, report['changed'])
            self.assertEqual(report['changed_byte_offsets'][field], [offset])
            if offset == 0x61:
                self.assertIn('DriveInfo.ID', report['changed'])
        b = sample(2, index=1)
        b['session'] = 'new'
        b['block']['inode'] += 1
        report = volume.validate_pair(sample(1), b)
        self.assertIn('session', report['changed'])
        self.assertIn('block.inode', report['changed'])
        self.assertIn('device_id', report['changed'])

    def test_malformed(self):
        for key, bad in [('sample_ns', True), ('p_status', -1), ('drive_ptr', 1 << 64),
                         ('drive_info_hex', '00'), ('free_space_hex', '  ' * 52),
                         ('g_fsys_hex', 'ff'*513), ('block', None), ('extra', 1)]:
            with self.assertRaises(ValueError):
                volume.validate_pair(sample(1), dict(sample(2), **{key: bad}))
        s = sample(1)
        del s['block']['size_512']
        with self.assertRaises(ValueError):
            volume.validate_pair(s, sample(2))

    def test_cli_only_reads_two_files(self):
        for code, second in [(0, json.dumps(sample(2))), (1, json.dumps(sample(1))),
                             (2, '{"a":1,"a":2}'), (2, ' ' * 65537)]:
            with patch.object(Path, 'lstat') as info, patch.object(Path, 'open') as read, \
                    contextlib.redirect_stdout(io.StringIO()) as out:
                info.return_value.st_mode = stat.S_IFREG
                read.side_effect = [io.BytesIO(json.dumps(sample(1)).encode()), io.BytesIO(second.encode())]
                self.assertEqual(volume.main(['first.json', 'second.json']), code)
                self.assertTrue(json.loads(out.getvalue())['diagnostic_only'])
                self.assertEqual([c.args for c in read.call_args_list], [('rb',), ('rb',)])

    def test_not_a_regular_file(self):
        with patch.object(Path, 'lstat') as info, patch.object(Path, 'open') as read:
            for mode in (stat.S_IFBLK, stat.S_IFCHR, stat.S_IFIFO, stat.S_IFLNK):
                info.return_value.st_mode = mode
                with self.assertRaises(ValueError):
                    volume.load_snapshot('not-a-snapshot')
            read.assert_not_called()


if __name__ == '__main__':
    unittest.main()
