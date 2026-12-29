"""Synthetic, redacted FX30 dmesg fragments; no device or private files needed."""
import json
import unittest

from usb_host_timeline import parse


START = '[ 1.000000] dwc3 f10c0000.usb: host init\n'
MSC = '''[ 1.1] usb 2-1: new SuperSpeedPlus USB device number 2 using xhci-hcd
[ 1.2] usb-storage 2-1:1.0: USB Mass Storage device detected
[ 1.3] scsi host0: usb-storage 2-1:1.0
[ 1.4] scsi 0:0:0:0: Direct-Access     REDACTED TEST 0001 PQ: 0 ANSI: 6
'''
EXIT = '[ 2.000000] dwc3 f10c0000.usb: host exit\n'
TAIL = '''[ 2.000200] usb usb2: USB disconnect, device number 1
[ 2.000260] usb 2-1: USB disconnect, device number 2
[ 2.035153] sd 0:0:0:0: [sda] Read Capacity(10) failed: Result: hostbyte=0x01
[ 2.035339] sd 0:0:0:0: [sda] Write Protect is off
[ 2.035439] sd 0:0:0:0: [sda] Asking for cache data failed
[ 2.036305] sd 0:0:0:0: [sda] Read Capacity(10) failed
[ 2.036515] sd 0:0:0:0: [sda] Attached SCSI disk
'''
CAP = '[ 1.5] sd 0:0:0:0: [sda] 4096 512-byte logical blocks: (2 MB)\n'


def kinds(window):
    return [event['kind'] for event in window['events']]


class TimelineTest(unittest.TestCase):
    def test_two_partition_teardown(self):
        parts = '[ 1.6]  sda: sda1 sda2\n'
        w, = parse(START + MSC + CAP + parts +
                   '[ 1.7] sd 0:0:0:0: [sda] Attached SCSI disk\n' + EXIT +
                   '[ 2.000255] usb 2-1: USB disconnect, device number 2\n'
                   '[ 2.002701] sd 0:0:0:0: [sda] Synchronize Cache(10) failed: Result: hostbyte=0x01\n')
        scan, = [e for e in w['events'] if e['kind'] == 'partition_scan']
        self.assertEqual(scan['nodes'], ['sda1', 'sda2'])
        self.assertEqual((scan['port'], scan['phase']), ('2-1', 'host'))
        self.assertEqual(w['events'][-1]['kind'], 'sync_failed')
        self.assertEqual(w['events'][-1]['after_exit_us'], 2701)

    def test_no_unbound_partition_claims(self):
        parts = '[ 1.6]  sda: sda1 sda2\n'
        for before, row in [('', parts), (CAP, parts.replace('sda2', 'sdb1')),
                            (CAP, parts.replace('sda2', 'sda1')), (CAP, parts.replace('sda2', 'sda0')),
                            (CAP.replace('4096', '0'), parts),
                            (CAP + '[ 1.55] usb 2-1: USB disconnect, device number 2\n', parts),
                            (CAP + '[ 1.55] sd 0:0:0:0: [sda] event_disconnect_node 8,0\n', parts),
                            (CAP + '[ 1.55] usb 2-1: new high-speed USB device number 3 using xhci-hcd\n', parts),
                            (CAP + '[ 1.55] scsi host0: usb-storage 1-1:1.0\n', parts),
                            (CAP + EXIT, parts.replace('1.6', '2.1'))]:
            w, = parse(START + MSC + before + row)
            self.assertNotIn('partition_scan', kinds(w))

    def test_blink(self):
        w, = parse(START + MSC + EXIT + TAIL)
        self.assertEqual(w['duration_us'], 1000000)
        self.assertEqual(kinds(w), ['usb_new', 'msc', 'scsi_host', 'direct_access',
                                    'disconnect', 'capacity_failed', 'cache_failed',
                                    'capacity_failed', 'disk_attached'])
        self.assertEqual(w['events'][5]['after_exit_us'], 35153)
        self.assertEqual(w['events'][-1]['phase'], 'post_exit')
        self.assertEqual(w['disk_attachments'], [])
        self.assertEqual(w['capacities'], [])
        self.assertNotIn('REDACTED', json.dumps(w))

    def test_live_capacity_and_disk(self):
        w, = parse(START + MSC + CAP + '''[ 1.6] sd 0:0:0:0: [sda] Attached SCSI disk
[ 1.7] usb 2-1: USB disconnect, device number 2
[ 1.8] sd 0:0:0:0: [sda] 100 512-byte logical blocks
''' + EXIT)
        self.assertEqual(w['capacities'], [{'disk': 'sda', 'bytes': 2097152}])
        self.assertEqual(w['disk_attachments'], ['sda'])
        self.assertEqual(w['events'][-1]['phase'], 'post_disconnect')

    def test_no_role_inference_or_orphan_data(self):
        self.assertEqual(parse('''dwc3 f10c0000.usb: host init
[ 0.1] usbcore: registered new interface driver usb-storage
[ 0.2] fusb_try_start_host host started (lc=10)
[ 0.3] dwc3 f10c0000.usb: device init
''' + MSC + CAP + EXIT + TAIL), [])

    def test_reused_hosts_reset_even_within_tail(self):
        a, b = parse(START + MSC + EXIT + START.replace('1.', '2.') + TAIL)
        self.assertNotIn('capacity_failed', kinds(a))
        self.assertEqual(kinds(b), [])
        self.assertIsNone(b['duration_us'])

    def test_truncation_and_time_reversal(self):
        a, b, c = parse(START + MSC + START.replace('1.', '3.') + CAP + START + EXIT)
        self.assertEqual([a['end'], b['end'], c['end']], ['next_init', 'clock_reset', 'exit'])
        self.assertEqual(kinds(c), [])
        self.assertEqual(parse(CAP + TAIL), [])

    def test_unrelated_disk_partition_zero_and_late_error(self):
        w, = parse(START + MSC + CAP.replace('0:0:', '4:0:', 1) +
                   CAP.replace('sda', 'sda1') + CAP.replace('4096', '0') +
                   '[ 1.6] sd 0:0:0:0: [sda] Read Capacity(16) failed\n' + EXIT +
                   '[ 99.0] sd 0:0:0:0: [sda] Read Capacity(10) failed\n')
        self.assertEqual(w['capacities'], [])
        self.assertEqual(kinds(w).count('capacity_failed'), 1)
        self.assertEqual(w['events'][-1]['phase'], 'host')

    def test_node_loss_without_usb_disconnect(self):
        w, = parse(START + MSC + '[ 1.41] sd 0:0:0:0: [sda] event_disconnect_node 8,0\n'
                   + CAP + EXIT)
        self.assertEqual(w['capacities'], [])
        self.assertEqual(w['events'][-1]['phase'], 'post_disconnect')

    def test_filtered_new_enumeration_ends_tail(self):
        w, = parse(START + MSC + EXIT +
                   '[ 2.0] usb 2-1: new high-speed USB device number 3 using xhci-hcd\n' + TAIL)
        self.assertNotIn('capacity_failed', kinds(w))

    def test_replug_drops_old_binding(self):
        w, = parse(START + MSC + '''[ 1.41] usb 2-1: USB disconnect, device number 2
[ 1.42] usb 2-1: new high-speed USB device number 3 using xhci-hcd
''' + CAP + EXIT)
        self.assertEqual(w['capacities'], [])


if __name__ == '__main__':
    unittest.main()
