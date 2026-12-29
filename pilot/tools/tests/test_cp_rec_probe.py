"""Offline fixtures for the FX30 6.01 PinMgr observation, never contact SDB."""
import struct
import unittest
from unittest.mock import Mock

import cp_rec_probe as probe


class ProbeTest(unittest.TestCase):
    def setUp(self):
        self.guards = dict(probe.GUARDS)
        self.frames = [self.frame(0, 0, 0)] * 2
        self.reads = []
        self.usb = Mock(return_value=dict(pid=519, uptime=10, disk=[]))
        self.ap = Mock(return_value=dict(state='STBY', first=(0, 0, 1, 1), second=(0, 0, 1, 1)))

    @staticmethod
    def frame(flag, a, b):
        data = bytearray(52)
        data[1:4] = bytes([flag, 1, 0])
        struct.pack_into('<QQ', data, 36, a, b)
        return bytes(data)

    def read(self, addr, size):
        self.reads.append((addr, size))
        if addr == 0x115B13C:
            self.assertEqual(size, 52)
            return self.frames.pop(0)
        return self.guards[addr]

    def observe(self):
        return probe.observe(self.read, self.ap, self.usb, pause=lambda _: None)

    def test_standby(self):
        data = self.observe()
        self.assertEqual(data['ap_consensus'], 'STBY')
        self.assertEqual(data['cp'][0]['flag_6d'], 0)
        self.assertEqual(self.reads, [(a, len(b)) for a, b in probe.GUARDS] + [(0x115B13C, 52)]*2)

    def test_cp_is_not_an_ap_vote(self):
        self.frames = [self.frame(1, 2**32 + i, 2**38) for i in range(2)]
        data = self.observe()
        self.assertEqual(data['ap_consensus'], 'STBY')
        self.assertEqual(data['cp'][1]['count_90'], 2**32 + 1)
        self.assertEqual(data['cp'][1]['count_98'], 2**38)

    def test_record_and_unknown(self):
        for cells, expected in [((1, 1, 0, 1), 'REC'), ((1, 1, 1, 0), 'REC'),
                                ((1, 1, 0, 0), 'REC'), ((1, 1, 1, 1), 'UNKNOWN')]:
            self.frames = [self.frame(0, 0, 0)] * 2
            self.ap.return_value = dict(first=cells, second=cells)
            self.assertEqual(self.observe()['ap_consensus'], expected)

    def test_ap_transition_or_slot_change(self):
        for cells in [(0, 0, 1, 1), (1, 1, 1, 0)]:
            self.frames = [self.frame(0, 0, 0)] * 2
            self.ap.side_effect = [dict(first=x, second=x) for x in [(1, 1, 0, 1), cells]]
            self.assertEqual(self.observe()['ap_consensus'], 'UNKNOWN')

    def test_bad_guard_stops_before_data(self):
        for address in self.guards:
            self.guards = dict(probe.GUARDS)
            self.guards[address] = b'bad'
            with self.assertRaises(ValueError):
                self.observe()
            self.assertEqual(len(self.frames), 2)

    def test_bad_frame_no_retry(self):
        self.frames[0] = bytes(51)
        with self.assertRaises(ValueError):
            self.observe()
        self.assertEqual(len(self.frames), 1)

    def test_session_change(self):
        for pid, uptime in [(520, 15), (519, 5)]:
            self.frames = [self.frame(1, 1, 1)] * 2
            self.usb.side_effect = [dict(pid=519, uptime=10), dict(pid=pid, uptime=uptime)]
            with self.assertRaises(ValueError):
                self.observe()

    def test_timeout_no_retry(self):
        read = Mock(side_effect=TimeoutError)
        with self.assertRaises(TimeoutError):
            probe.observe(read, self.ap, self.usb)
        read.assert_called_once()


if __name__ == '__main__':
    unittest.main()
