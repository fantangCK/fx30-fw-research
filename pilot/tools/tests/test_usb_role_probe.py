import unittest

from usb_role_probe import (beets_delta, beets_cc_delta, disk_command, irq_counts, parse, parse_disk,
                            parse_services, parse_storage, parse_threads, verify_window, driver_command, parse_driver)


SAMPLE = '''450.11 1285.64
520
 CPU0 CPU1 CPU2 CPU3
 99: 1 0 1 0 GIC-0 99 Edge vbus1
100: 0 0 0 0 GIC-0 100 Edge vbus0
103: 9 0 0 0 GIC-0 103 Edge Beets
soc:fusb_otg
USB_HOST=0
USB=1
UDC
not attached
PM
suspended
suspended
FUSB
    vbus[USB_OTG_VBUS_PORT1]  =0
    vbus[USB_OTG_VBUS_PORT1]  =0
extcon drd=0(host=1)
extcon typec orientation=0(flipped=1)
BUS
DISK
END
'''


SERVICES = """520
7f01-7f02 r-xp 00000000 fc:8f 4128   /usr/lib/libIMDB.so
7f04-7f05 r-xp 00000000 fc:8f 4141   /usr/lib/libInfraUsbCmn.so
MAPS_OK
520
END
"""


class UsbRoleProbeTests(unittest.TestCase):
    def test_beets_cache_not_policy(self):
        old = '[  1.000000] USB Beets IF Driver: Disconnected\n'
        def group(*lines):
            return ''.join(f'[  547.0491{i:02d}] USB Beets IF Driver: {text}\n'
                           for i, text in enumerate(lines))
        disconnected = group('Disconnected', 'Data Role : Unknown',
                             'Power Role : Unknown', 'Type : NOT_CONNECTED')
        r = beets_delta(old, old + disconnected)
        self.assertEqual((r['cc'], r['power'], r['type']), (None, 'Unknown', 'NOT_CONNECTED'))
        data = 'Data Role : DFP (communications_capable = 1, suspend_supported = 0'
        source = group('Connected with CC2', data, 'Power Role : Source (5000mV/900mA)',
                       'Type : other (non-PD USB Device)')
        r = beets_delta('', source)
        self.assertEqual((r['cc'], r['power'], r['data']), (2, 'Source', 'DFP'))
        self.assertNotIn('policy', r)
        self.assertNotIn('source_confirmed', r)
        for bad in (old, disconnected, old + source * 2, old + source[:-1],
                    old + source.replace('CC2', 'CC3'), old + source.replace('049102', '049100'),
                    old + source.replace('Connected with CC2', 'Disconnected'),
                    old + disconnected.replace('Unknown', 'Source'), old + source + old):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                beets_delta(old, bad)

    def test_cc_polarity_is_not_a_power_receipt(self):
        before = '[  501.000000] USB Beets IF Driver: Disconnected\n'
        group = ('[  509.139570] USB Beets IF Driver: Test : READ_CC_POLARITY\n'
                 '[  509.140538] USB Beets IF Driver: Accepted\n'
                 '[  509.140578] USB Beets IF Driver: CC_POLARITY = 0x00\n')
        for value in (0, 1, 2):
            self.assertEqual(beets_cc_delta(before, before + group.replace('0x00', f'0x0{value}')),
                             {'reported_cc': value or None})
        for bad in ('', group, before, before + group * 2, before + group[:-1],
                    before + group.replace('Accepted', 'Error'), before + group.replace('0x00', '0x03'),
                    before + group.replace('140578', '140538'), before + group.replace('509.', '499.'),
                    before + group.replace('READ_CC_POLARITY', 'READ_VBUS_CURRENT')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                beets_cc_delta(before, bad)
        with self.assertRaises(ValueError):
            beets_delta(before, before + group)

    def test_disk_evidence(self):
        for name in ('sda1', '../sda', 'sda; echo', '', 'mmca'):
            with self.assertRaises(ValueError):
                disk_command(520, name)
        for pid in (True, 0, -1, '520;id'):
            with self.assertRaises(ValueError):
                disk_command(pid, 'sda')
        self.assertNotIn('/dev/sda', disk_command(520, 'sda'))
        self.assertEqual(disk_command(520, 'sda').count('ls -ld /sys/class/block/sda '), 2)
        for i, name in enumerate(('sda', 'sdb', 'sdc', 'sdd', 'sde')):
            single = (f'lrwxrwxrwx    1 root     0    0 Jan  1 00:10 /sys/class/block/{name} -> '
                      f'../../devices/platform/usb2/2-1/2-1:1.0/host0/block/{name}\n'
                      f'  10499 /sys/class/block/{name}\n8:{i*16}\n2048\n0\n512\n4096\n')
            def sample(a, b):
                return '520\n' + a + 'NEXT\n' + b + '520\nEND\n'
            row = parse_disk(sample(single, single), 520, name)
            self.assertEqual(row['bytes'], 1048576)
            self.assertEqual(row['sony_usb_table'], None if i == 4 else
                             {'fsys_id':26+i, 'media_config_id':0xd600+16*i})
            for bad in (single.replace('usb2/', 'usb1/'), single.replace('8:', '9:'),
                        single.replace('host0/block/', 'host0/other/')):
                self.assertIsNone(parse_disk(sample(bad, bad), 520, name)['sony_usb_table'])
            with self.assertRaises(ValueError):
                parse_disk(sample(single, single.replace('2048', '0')), 520, name)
            for bad in (single.replace('class/block/', 'class/bad/'), single.replace(' -> ', ' '),
                        single.replace('2048', '-1'), single.replace('2048', str(1<<60)),
                        single.replace('2048', 'bad'), single.replace('8:', 'X:')):
                with self.assertRaises(ValueError):
                    parse_disk(sample(bad, bad), 520, name)

    def test_block_observation(self):
        disk = dict(node='sda', dev='8:0', inode=10499, bytes=1048576, block_ro=False,
                    logical=512, physical=4096, usb_ancestor=True,
                    sysfs_path='/sys/devices/platform/usb2/2-1/2-1.3/2-1.3:1.0/host0/block/sda')
        interface = '/sys/bus/usb/devices/2-1.3:1.0'
        self.assertIn(interface + '/driver', driver_command(520, disk))
        line = ('  10499 /sys/class/block/sda\n08\n'
                f'lrwxrwxrwx 1 root root 0 Jan  1 00:10 {interface}/driver -> ../../../../bus/usb/drivers/uas\n')
        data = '520\n' + line + 'NEXT\n' + line + '520\nEND\n'
        block = parse_driver(data, 520, disk)
        self.assertEqual(block, dict(name='sda', dev='8:0', inode=10499, size_512=2048,
                         ro=0, logical=512, physical=4096, sysfs_path=disk['sysfs_path'], transport='uas'))
        self.assertEqual(parse_driver(data.replace('uas','usb-storage'), 520, disk)['transport'], 'usb-storage')
        for bad in (data.replace('10499','123'), data.replace('08','01'), data.replace('uas','foo'),
                    data.replace('uas','usb-storage',1), data.replace('2-1.3','2-1.5'), data.replace('520','521')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                parse_driver(bad,520,disk)
        # The diagnostic JSON is the actual block input to the offline validator.
        from .test_usb_fsys_volume import sample
        from usb_fsys_volume import validate_pair
        disk.update(bytes=1 << 32, logical=4096)
        first, second = sample(1), sample(2)
        first['block'] = second['block'] = parse_driver(data, 520, disk)
        result = validate_pair(first, second)
        self.assertTrue(result['consistent'], result)
        for name in ('sda1','sda;id','../sda'):
            with self.assertRaises(ValueError):
                driver_command(520,dict(disk,node=name))
        for name in ('2-1.3:1.0;id','2-1.3:1.0/../x','3-1.3:1.0'):
            path = disk['sysfs_path'].replace('2-1.3:1.0',name)
            with self.assertRaises(ValueError):
                driver_command(520,dict(disk,sysfs_path=path))

    def test_storage_not_mount_proof(self):
        rows = ('520\nnodev\tsysfs\n\text2\n\tvfat\n\tfuseblk\nFS_OK\n'
                'lrwx------ 1 root root 64 Dec 29 21:10 84 -> /dev/sda\n'
                'FD_OK\nMOUNTS_OK\n520\nEND\n')
        info = parse_storage(rows, 520)
        self.assertEqual(info, dict(block_fs=['ext2', 'fuseblk', 'vfat'],
                                    im_block_nodes=['sda'], linux_sd_mounts=[]))
        deleted = rows.replace('/dev/sda', '/dev/sda1 (deleted)')
        self.assertEqual(parse_storage(deleted, 520)['im_block_nodes'], ['sda1'])
        mnt = '35 12 8:1 / /mnt/usb rw,relatime - exfat /dev/sda1 rw\n'
        other = rows.replace('MOUNTS_OK', mnt + 'MOUNTS_OK').replace('\tvfat', '\texfat\n\tvfat')
        self.assertEqual(parse_storage(other, 520)['linux_sd_mounts'],
                         [dict(node='sda1', dev='8:1', fs='exfat', mount_id=35, mode='rw')])
        no_fd = rows[:rows.index('lrwx')] + rows[rows.index('FD_OK'):]
        self.assertEqual(parse_storage(no_fd, 520)['im_block_nodes'], [])
        for bad in (rows.replace('FD_OK', ''), rows.replace('MOUNTS_OK', ''),
                    rows.replace('520\nEND', '521\nEND'), rows.replace('sysfs', 'other'),
                    rows.replace('sda', 'sda/child'), rows.replace('sda', 'mmcblk0'),
                    other.replace('8:1', '8:Z'), other.replace('rw,relatime', 'ro,rw')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                parse_storage(bad, 520)

    def test_media_cache(self):
        from usb_role_probe import media_cache
        import struct
        def fixture(count=2, second=None, altered=False):
            calls=[]
            def read(addr, size):
                calls.append(addr)
                if addr==0x968f298:
                    self.assertEqual(size,4)
                    return struct.pack('<I', count if len(calls)==1 or second is None else second)
                self.assertEqual(size,12)
                if addr==0x968f018:
                    return struct.pack('<III', 0x1000, 0, 0)
                self.assertEqual(addr,0x968f040)
                return struct.pack('<III', 0x2000, 7, 2 if altered and calls.count(addr)>1 else 3)
            return read
        rows=media_cache(fixture())
        self.assertEqual(rows[1],dict(id='0x2000',id_offset=7,media_index=3,callback_filtered=True))
        self.assertFalse(rows[0]['callback_filtered'])
        for read in (fixture(0),fixture(17),fixture(second=1),fixture(altered=True)):
            with self.assertRaises(ValueError):
                media_cache(read)

    def test_model_table(self):
        from usb_role_probe import media_model
        for ids, matches in [((0x1000,0x1010,0),[]), ((0x1000,0x1010,0x2000),[2]),
                             ((0x2000,0x1010,0x2000),[0,2])]:
            values = (*ids, 0)
            result = media_model(dict(first=values,second=values))
            self.assertEqual(result['usb_id_indices'], matches)
            self.assertEqual(result['model_852'], 0)
        for bad in [values[:-1], (1,2,3,1), (*ids,1)]:
            with self.assertRaises(ValueError):
                media_model(dict(first=values,second=bad))

    def test_storage_window(self):
        before = parse(SAMPLE)
        after = parse(SAMPLE.replace('450.11', '452.20'))
        verify_window(before, after)
        for field, value in (('pid', 521), ('uptime', 2), ('bus', ['usb2']), ('disk', ['sda']),
                             ('extcon', ['USB_HOST=1', 'USB=0']), ('udc', ['configured']),
                             ('irq', {'Beets': 17}), ('fusb', [])):
            with self.subTest(field=field), self.assertRaises(ValueError):
                verify_window(before, dict(after, **{field: value}))

    def test_usb_threads(self):
        rows = ('520\n/proc/520/task/650/comm:Hotplug\n'
                '/proc/520/task/715/comm:AppFw\nTHREADS_OK\n520\nEND\n')
        self.assertEqual(parse_threads(rows, 520), {'Hotplug': [650]})
        active = rows.replace('THREADS_OK', '/proc/520/task/818/comm:UsbHostStorage\nTHREADS_OK')
        self.assertEqual(parse_threads(active, 520)['UsbHostStorage'], [818])
        for bad in (rows.replace('AppFw', 'BusPower'), rows.replace('THREADS_OK', ''),
                    rows.replace('Hotplug', 'HotplugOther'), rows.replace('/520/', '/521/'),
                    rows.replace('715', '650'), rows.replace('520\nEND', '522\nEND')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                parse_threads(bad, 520)

    def test_service_map(self):
        self.assertEqual(parse_services(SERVICES, 520), ['libIMDB.so', 'libInfraUsbCmn.so'])
        host = '7f10-7f11 r-xp 00000000 fc:8f 4100   /usr/lib/libInfraUsbHostStorage.so\n'
        loaded = SERVICES.replace('MAPS_OK', host + 'MAPS_OK')
        self.assertIn('libInfraUsbHostStorage.so', parse_services(loaded, 520))
        for name in ('libObj', 'libNetServiceEther'):
            self.assertIn(name + '.so', parse_services(loaded.replace('libInfraUsbCmn', name), 520))

    def test_media_layers_do_not_imply_host_storage(self):
        entries = ''.join(f'7f10-7f11 r-xp 00000000 fc:8f {i} /usr/lib/libInfraMedia{part}.so\n'
                          for i, part in enumerate(('Config', 'Detect', 'Mount'), 4200))
        rows = SERVICES.replace('MAPS_OK', entries + 'MAPS_OK')
        self.assertEqual(parse_services(rows, 520), ['libIMDB.so', 'libInfraMediaConfig.so',
                         'libInfraMediaDetect.so', 'libInfraMediaMount.so', 'libInfraUsbCmn.so'])
        for bad in ('MediaConfigBackup', 'MediaMountHelper', 'Media', 'AdjMedia'):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                parse_services(rows.replace('MediaMount', bad), 520)

    def test_require_same_app_and_complete_maps(self):
        for invalid in (SERVICES.replace('520', '521', 1), SERVICES.replace('520\nEND', '12\nEND'),
                        SERVICES.replace('MAPS_OK', ''), SERVICES.replace('libIMDB', 'libFake'),
                        SERVICES.replace('r-xp', 'rw-p'), SERVICES.replace('END', '')):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                parse_services(invalid, 520)

    def test_unplugged(self):
        state = parse(SAMPLE)
        self.assertEqual((state['uptime'], state['pid']), (450.11, 520))
        self.assertEqual(state['irq'], {'vbus1': 2, 'vbus0': 0, 'Beets': 9})
        self.assertEqual(state['extcon'], ['USB_HOST=0', 'USB=1'])
        self.assertEqual(state['pm'], ['suspended'] * 2)
        self.assertEqual(len(state['fusb']), 4)
        self.assertEqual((state['bus'], state['disk']), ([], []))

    def test_one_cpu(self):
        self.assertEqual(irq_counts(['CPU0', '99: 2 vbus1', '100: 0 vbus0',
                                     '103: 12 Beets'])['Beets'], 12)

    def test_invalid_irq(self):
        rows = SAMPLE.splitlines()[2:6]
        for bad in (rows[1:], rows[:-1], rows + rows[:1], rows + rows[-1:],
                    rows[:-1] + ['103: 9 0 0 GIC-0 103 Edge Beets'],
                    ['CPU0 CPU0 CPU2 CPU3'] + rows[1:]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                irq_counts(bad)

    def test_incomplete_or_ambiguous_sample(self):
        for old, new in [('450.11', 'nan'), ('450.11', '-1'), ('520', '0'),
                         ('520', '521 520'), ('520\n', ''), ('USB=1\n', ''),
                         ('BUS\nDISK', 'DISK\nBUS'), ('UDC', 'UDC\nUDC'),
                         ('PM\n', ''), ('END\n', '')]:
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                parse(SAMPLE.replace(old, new))


if __name__ == '__main__':
    unittest.main()
