"""Host fixtures for the bounded, camera-local USB-LAN comparison trace."""
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest

from usb_lan_trace import command, location, kernel_delta

BOOT = '12345678-1234-1234-1234-1234567890ab'


class TraceTest(unittest.TestCase):
    def test_delta(self):
        a = '[  2.123456] usbcore: registered usb-storage\n'
        b = '[ 11.234567] dwc3 f10c0000.usb: host init\n'
        self.assertEqual(kernel_delta(a, a+b, BOOT, BOOT), b)
        for new, boot in [(b, BOOT), (a+b, 'x'), (a+b+a, BOOT), (a+b[:-1], BOOT)]:
            with self.assertRaises(ValueError):
                kernel_delta(a, new, BOOT, boot)

    def test_bounds(self):
        self.assertLess(len(command(519, BOOT)), 4000)
        for pid, boot in [(0, BOOT), ('519;', BOOT), (519, 'x;id')]:
            with self.assertRaises(ValueError):
                command(pid, boot)

    @unittest.skipUnless(os.name == 'posix', 'requires sh')
    def test_capture(self):
        with tempfile.TemporaryDirectory() as tmp:
            def write(p, content):
                path = Path(tmp+p)
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(content+'\n')
            for p, value in {'/proc/mounts': 'none '+tmp+'/tmp_wbshd tmpfs rw,relatime 0 0',
                             '/proc/sys/kernel/random/boot_id': BOOT, '/proc/519/comm': 'im.elf',
                             '/proc/interrupts': ' CPU0\n1: 3 Edge Beets',
                             '/proc/udm/fusb': 'vbus[USB_OTG_VBUS_PORT1]  =0',
                             '/sys/class/extcon/extcon0/state': 'USB_HOST=0\nUSB=1',
                             '/sys/class/udc/f10c0000.usb/state': 'not attached'}.items():
                write(p, value)
            for suffix in ['', '/f10c0000.usb']:
                base = '/sys/devices/platform/soc/f1080000.usbs'+suffix+'/power/'
                write(base+'control', 'auto')
                write(base+'runtime_status', 'suspended')
            Path(tmp+'/tmp_wbshd').mkdir()
            script = command(519, BOOT, trial=True)
            for prefix in ['/tmp_wbshd', '/sys/', '/proc/519/', '/proc/interrupts', '/proc/mounts', '/proc/udm/']:
                script = script.replace(prefix, tmp+prefix)
            script = script.replace('/proc'+tmp+'/sys/', tmp+'/proc/sys/')
            def run():
                return subprocess.run(['sh', '-c', script], capture_output=True, text=True, timeout=2)
            self.assertIn('START', run().stdout)
            self.assertNotIn('START', run().stdout)
            time.sleep(.35)
            write('/sys/bus/usb/devices/2-1/idVendor', '0781')
            write('/sys/bus/usb/devices/2-1/idProduct', 'abcd')
            for node, first, size in [('sda', 0, 65536), ('sda1', 2048, 1024), ('sda2', 3072, 60000)]:
                path = '/sys/class/block/'+node+'/'
                write(path+'size', str(size))
                write(path+'ro', '0')
                write(path+'dev', '8:'+str(0 if not first else node[-1]))
                if first:
                    write(path+'start', str(first))
                else:
                    write(path+'queue/logical_block_size', '512')
            write('/sys/class/extcon/extcon0/state', 'USB_HOST=1\nUSB=0')
            time.sleep(3)
            log = Path(tmp+location(True)+'/trace').read_text()
            self.assertIn('USB_HOST=0', log)
            self.assertIn('USB_HOST=1', log)
            self.assertIn('2-1:0781:abcd', log)
            self.assertIn('sda:8:0:0:65536:0:512', log)
            self.assertIn('sda1:8:1:2048:1024:0:-', log)
            self.assertIn('sda2:8:2:3072:60000:0:-', log)
            self.assertIn('END ', log)
