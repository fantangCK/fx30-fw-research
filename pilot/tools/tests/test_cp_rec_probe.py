"""Offline fixtures for the FX30 6.01 PinMgr observation, never contact SDB."""
import contextlib
import hashlib
import json
from pathlib import Path
import sqlite3
import io
import os
import struct
import unittest
from unittest.mock import Mock, patch

import cp_rec_probe as probe
import sdb_read


class SdbCliTests(unittest.TestCase):
    def test_missing_token_never_contacts_camera(self):
        with patch.dict(os.environ, {'SDB_TOKEN': ''}), patch.object(sdb_read.sdb, 'connect') as connect, \
             patch.object(sdb_read.subprocess, 'run') as run, contextlib.redirect_stderr(io.StringIO()):
            for action in ('cp', 'rec', 'thermal'):
                with self.subTest(action=action), self.assertRaises(SystemExit):
                    sdb_read.main([action])
            connect.assert_not_called()
            run.assert_not_called()

    def test_rec_count_is_bounded(self):
        with patch.dict(os.environ, {'SDB_TOKEN': 'fixture'}), patch.object(sdb_read, 'rec_sample', return_value={}) as sample, \
             patch.object(sdb_read.time, 'sleep') as sleep, contextlib.redirect_stdout(io.StringIO()), \
             contextlib.redirect_stderr(io.StringIO()):
            for count in ('0', '61'):
                with self.assertRaises(SystemExit):
                    sdb_read.main(['rec', 'example.invalid', '--count', count])
            sample.assert_not_called()
            sdb_read.main(['rec', 'example.invalid', '--count', '2'])
            self.assertEqual(sample.call_count, 2)
            sleep.assert_called_once_with(1)

    def test_cp_words_and_alignment(self):
        output = io.StringIO()
        with patch.dict(os.environ, {'SDB_TOKEN': 'fixture'}), patch.object(sdb_read, 'cp_read', return_value=bytes(range(4))) as read, \
             contextlib.redirect_stdout(output), contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):
                sdb_read.main(['cp', '--size', '3'])
            read.assert_not_called()
            sdb_read.main(['cp', 'example.invalid', '--address', '0x20', '--size', '4'])
            read.assert_called_once_with('example.invalid', 'fixture', 32, 4)
        self.assertEqual(output.getvalue().strip(), '0x00000020 00010203 words=0x03020100')

    def test_thermal_requires_end_marker(self):
        with patch.dict(os.environ, {'SDB_TOKEN': 'fixture'}), patch.object(sdb_read.subprocess, 'run') as run, \
             patch.object(sdb_read.sys, 'stdout'):
            run.return_value.stdout = b'incomplete'
            with self.assertRaisesRegex(SystemExit, 'Incomplete'):
                sdb_read.main(['thermal', 'example.invalid'])
            run.return_value.stdout = b'TEMP_CHECK_END\n'
            sdb_read.main(['thermal', 'example.invalid'])
            self.assertNotIn('fixture', run.call_args.args[0])


@unittest.skipUnless(os.getenv('PILOT_TEST_CP_DEVICE') or os.getenv('FX30_CP_DIR'), 'private FX30 image and analysis not supplied')
class DeviceIndexTest(unittest.TestCase):
    def test_pinmgr_image_and_calls(self):
        root = Path(os.getenv('PILOT_TEST_CP_DEVICE') or os.environ['FX30_CP_DIR']).resolve()
        analysis = Path(os.getenv('FX30_CP_ANALYSIS') or root / 'analysis').resolve()
        image = (root / 'cpapp-b.bin').read_bytes()
        meta = json.loads((analysis / 'manifest.json').read_text(encoding='utf8'))
        index = analysis / 'symbols.sqlite3'
        self.assertEqual(hashlib.sha256(image).hexdigest(),
                         'db3a6565e77861a6bc4f485d29808869c64b076e9b406add9f7970743c7250e7')
        self.assertEqual(hashlib.sha256(index.read_bytes()).hexdigest(), meta['sha256'][index.name])
        base = int(meta['base'], 0)
        self.assertEqual(base, 0x108000)
        for va, code in probe.GUARDS:
            self.assertEqual(image[va-base:va-base+len(code)], code, hex(va))
        # SyncData base getter and the two u64 copies into PinMgr. Neither
        # counter is an independent readout from storage.
        for va, code in ((0x63991A, '49f25810c0f2af107047'),
                         (0x638658, 'd0f8a826d0f8ac36c1e92423d0f8b026d0f8b436c1e92623'),
                         (0x1C3C90, '04f5d5630fcb59405040084340f0c880')):
            self.assertEqual(image[va-base:va-base+len(code)//2].hex(), code, hex(va))
        # PinMgr accessor, start, stop, then normal InfraBB stop calls.
        # Names inferred from logs do not establish command or I/O semantics.
        with contextlib.closing(sqlite3.connect(index.as_uri() + '?mode=ro', uri=True)) as db:
            for site, target in ((0x1B021E, 0x63882A), (0x1C03A6, 0x1A269C),
                                 (0x1B04FE, 0x1A2964), (0x1C049E, 0x1A2964),
                                 (0x1C3D9C, 0x62D46E), (0x1C3DA2, 0x6379B0),
                                 (0x1C3E2C, 0x62D38C), (0x62D3A8, 0x62F4F2)):
                rows = db.execute("SELECT target_va, bytes_hex FROM calls_xrefs WHERE site_va=? "
                                  "AND isa='Thumb' AND target_isa='Thumb' AND mnemonic='bl' "
                                  "AND method='flow'", (f'0x{site:08x}',)).fetchall()
                self.assertEqual(rows, [(f'0x{target:08x}', image[site-base:site-base+4].hex())])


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
