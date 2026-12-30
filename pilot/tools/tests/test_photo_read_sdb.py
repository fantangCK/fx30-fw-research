"""Offline SDB transport fixture for photo/REC snapshots; no device I/O."""
import struct
import unittest
from unittest.mock import patch

import photo_read_sdb as photo
import sdb_read as rec


class PhotoReadTest(unittest.TestCase):
    def setUp(self):
        self.base = 0x10000000
        self.replies = []
        self.reads = []
        self.values = [2, 1, 0, 0, 0]
        self.fields = list(photo.FIELDS.values())
        self.flip = None
        self.changed_base = False

    def sendall(self, cmd):
        if cmd == b'APMEM BASE\n':
            base = self.base + (4096 if self.changed_base and self.reads else 0)
            self.replies.append(f'OK {base:#x}')
            return
        op, sub, addr, size = cmd.split()
        self.assertEqual((op, sub), (b'APMEM', b'READ'))
        addr, size = int(addr, 16) - self.base, int(size)
        self.reads.append((addr, size))
        for i, (leaf, cell, width, code) in enumerate(self.fields):
            if addr == leaf:
                raw = code
            elif addr == cell:
                raw = self.values[i].to_bytes(width, 'little')
            else:
                continue
            self.assertEqual(size, len(raw))
            if len(self.reads) == self.flip:
                raw = bytes([raw[0] ^ 1]) + raw[1:]
            self.replies.extend([f'OK {size}', raw])
            return
        self.fail('unexpected read')

    def sample(self, fn=photo.sample):
        self.reads.clear()
        with patch.object(rec.sdb, 'connect') as connect, \
             patch.object(rec.sdb, 'recv_line', lambda _: self.replies.pop(0)), \
             patch.object(rec.sdb, 'recv_exact', lambda _, n: self.replies.pop(0)):
            connect.return_value.__enter__.return_value = self
            return fn('mock', 'mock')

    def test_still_modes(self):
        for values, state in [([2,1,0,0,0], 'USER_AF_OFF'), ([2,1,1,0,0], 'USER_AF_ON'),
                              ([2,1,0,1,0], 'USER_S2'), ([2,1,1,1,4], 'OTHER_S2'),
                              ([3,1,0,0,0], 'NOT_STILL'), ([2,0,0,0,0], 'BLOCKED'),
                              ([2,1,2,0,0], 'UNKNOWN')]:
            self.values = values
            self.assertEqual(self.sample()['state'], state)
            self.assertEqual(self.reads.count((0x822AECC, 1)), 2)

    def test_bad_data(self):
        self.flip = 9
        self.assertEqual(self.sample()['state'], 'UNKNOWN')
        self.flip = 2
        with self.assertRaisesRegex(RuntimeError, 'getter'):
            self.sample()
        self.flip = None
        self.changed_base = True
        with self.assertRaisesRegex(RuntimeError, 'changed'):
            self.sample()

    def test_s2_trace(self):
        self.flip = 8  # a single short pulse after five signature checks
        data = self.sample(photo.s2_trace)
        self.assertEqual([value for _, value in data['s2']], [0, 0, 1] + [0] * 9)
        self.assertEqual(self.reads[5:], [(0x822AECC, 1)] * 12)
        self.assertNotIn('state', data)  # a pulse alone cannot identify its source
        self.changed_base = True
        with self.assertRaisesRegex(RuntimeError, 'changed'):
            self.sample(photo.s2_trace)

    def test_s2_window_guards(self):
        with patch.object(photo, 'rec_sample', return_value={'state': 'REC'}), \
             patch.object(photo, 'sample') as still:
            self.assertEqual(list(photo.s2_window('mock', 'mock', 10)), [])
            still.assert_not_called()
        with patch.object(photo, 'rec_sample', return_value={'state': 'STBY'}), \
             patch.object(photo, 'sample', side_effect=[{'state': 'USER_AF_OFF'}, {'state': 'NOT_STILL'}]), \
             patch.object(photo, 's2_trace', return_value={'s2': []}) as trace:
            self.assertEqual(len(list(photo.s2_window('mock', 'mock', 10))), 4)
            self.assertEqual(trace.call_count, 4)

    def test_profile(self):
        self.fields = list(photo.PROFILE.values())
        self.values = [2, 1, 0, 0, 1, 5, 1, 1, 2]
        with patch.object(photo, 'rec_sample', return_value={'state': 'STBY'}):
            data = self.sample(photo.profile)
            self.assertEqual(data['drive'], 'SINGLE')
            self.assertIsNone(data['speed'])  # stored 0 does not imply active Hi+
            self.assertEqual(data['format'], 'RAW+JPEG')
            self.assertEqual(data['af_w_shutter'], 'OFF')
            self.assertEqual(data['shutter'], 'ELECTRONIC')
            for types in ([0, 2], [1, 0], [2, 2], [1, 3]):
                self.values[-2:] = types
                self.assertEqual(self.sample(photo.profile)['shutter'], 'UNCONFIRMED')
            self.values[-2:] = [1, 2]
            self.values[2:5] = [1, 1, 3]
            data = self.sample(photo.profile)
            self.assertEqual(data['speed'], 'Hi')
            self.assertIsNone(data['raw_type'])
            self.values[3] = 4
            self.assertEqual(self.sample(photo.profile)['state'], 'UNKNOWN')
            self.values[3] = 0
            self.flip = len(self.fields) + 3
            self.assertEqual(self.sample(photo.profile)['state'], 'UNKNOWN')
            self.flip = None
            self.values[0] = 3
            self.assertEqual(self.sample(photo.profile)['state'], 'NOT_STILL')
        with patch.object(photo, 'rec_sample', return_value={'state': 'REC'}):
            self.assertEqual(self.sample(photo.profile)['state'], 'REC')
            self.assertFalse(self.reads)
        with patch.object(photo, 'rec_sample', side_effect=[{'state': 'STBY'}, {'state': 'REC'}]):
            self.assertEqual(self.sample(photo.profile)['state'], 'UNKNOWN')

    def test_contacts(self):
        self.fields = list(photo.CONTACTS.values())
        self.values = [2, 1 << 32, 0, 0, 0, 298, 298]
        with patch.object(photo, 'rec_sample', return_value={'state': 'STBY'}):
            data = self.sample(photo.contacts)
            self.assertEqual(data['state'], 'STABLE')
            self.assertEqual(data['points'][0]['lock'], (0, 1))
            self.assertEqual(data['points'][0]['cap'], (0, 0))
            self.assertEqual(data['raw'], (298, 298))
            self.assertEqual(self.reads.count((0x8362ae4, 8)), 12)
            self.assertEqual(self.reads.count((0x8362b20, 8)), 12)
            self.values[1:3] = [1, 1]
            data = self.sample(photo.contacts)
            self.assertEqual(data['points'][0]['cap'], (1, 0))
            self.assertEqual(data['points'][0]['s2'], 0)  # keep disagreement
            self.flip = len(self.fields) + 2  # LOCK changed within first point
            self.assertIsNone(self.sample(photo.contacts)['points'][0]['lock'])
            self.flip = None
            self.values[2] = 2
            self.assertEqual(self.sample(photo.contacts)['state'], 'UNKNOWN')
            self.values[0] = 3
            self.assertEqual(self.sample(photo.contacts)['state'], 'NOT_STILL')
        with patch.object(photo, 'rec_sample', return_value={'state': 'UNKNOWN'}):
            self.assertEqual(self.sample(photo.contacts)['state'], 'UNKNOWN')
            self.assertFalse(self.reads)
        self.values[0:3] = [2, 0, 0]
        with patch.object(photo, 'rec_sample', side_effect=[{'state': 'STBY'}, {'state': 'REC'}]):
            self.assertEqual(self.sample(photo.contacts)['state'], 'UNKNOWN')

    def test_buffers(self):
        self.fields = list(photo.BUFFERS.values())
        self.values = [2, 1, 0, 1, 0, 24, 10, 2, 3, 5, 1, 0, 4, 0, 2, 1]
        with patch.object(photo, 'rec_sample', return_value={'state': 'STBY'}):
            data = self.sample(photo.buffers)
            self.assertEqual(data['state'], 'STABLE')
            self.assertEqual(data['fields']['raw_alloc'], 10)
            self.assertEqual(data['fields']['pending1'], 4)
            self.assertEqual(data['fields']['pending_pseudo'], 2)
            self.assertEqual(data['fields']['writing_pseudo'], 1)
            self.assertEqual(self.reads.count((0x8321efc, 4)), 2)
            self.flip = len(self.fields) + 7
            data = self.sample(photo.buffers)
            self.assertEqual(data['state'], 'UNKNOWN')
            self.assertNotIn('fields', data)
            self.flip = None
            self.values[1] = 0
            self.assertEqual(self.sample(photo.buffers)['state'], 'NOT_CONTINUOUS')
            self.values[1] = 1
            self.values[10] = 2
            self.assertEqual(self.sample(photo.buffers)['state'], 'UNKNOWN')
        with patch.object(photo, 'rec_sample', return_value={'state': 'REC'}):
            self.assertEqual(self.sample(photo.buffers)['state'], 'REC')
            self.assertFalse(self.reads)

    def test_plan(self):
        fields = dict.fromkeys(photo.BUFFERS, 0)
        fields.update(mode=2, drive=1, raw_max=24, raw_alloc=298, raw_free_cp=2,
                      raw_free_mp=296, raw_free=298)
        values = {0x11f706c: 1, 0x12bd7d8: 1, 0x12dadb4: 0x12cfda4,
                  0x11f7028: 3, 0x12bd7dc: 3, 0x12cfdc0: 4,
                  0x1547838: 35, 0x1547844: 6, 0x154784c: 6, 0x155ab64: 1529354533}
        def read(addr, size):
            if addr == 0x154c0cc:
                return struct.pack('<III', 298, 2, 24)
            return values.get(addr, 0).to_bytes(size, 'little')

        with patch.object(photo, 'profile', return_value=dict(state='STILL', first=(2,1,1,0,1,5,0,1,2))), \
             patch.object(photo, 'buffers', return_value=dict(state='STABLE', fields=fields)), \
             patch.object(photo, 'rec_sample', return_value=dict(state='STBY')) as rec_guard, \
             patch.object(photo, '_plan_code') as verify, \
             patch.object(photo, 'cp_read', side_effect=lambda h,t,a,n: read(a,n)) as cp:
            plan = lambda: photo.capture_plan('mock', 'mock')
            observed = plan()['plan']
            self.assertEqual(observed['cap_mode'], 1)
            self.assertEqual(observed['route_value'], 4)
            self.assertEqual(observed['flags'], 3)
            self.assertEqual([observed[k] for k in ('last_seq','last_cont','last_exp','callback_tick')],
                             [35,6,6,1529354533])
            verify.assert_called_once()
            for addr in (0x154c112, 0x12dadb4):
                cp.reset_mock()
                values[addr] = values.get(addr, 0) ^ 1
                self.assertEqual(plan()['state'], 'UNKNOWN')
                self.assertFalse(any(c.args[2] == 0x12cfdc0 for c in cp.call_args_list))
                values[addr] ^= 1
            for addr in (0x12dadb4, 0x12cfdc0, 0x155d693, 0x11f7028, 0x12bd7dc, 0x12bc9e8,
                         0x1547838, 0x1547844, 0x154784c, 0x155ab64):
                counter = iter((0, 1, 0, 0))
                def changing(h,t,a,n):
                    x=read(a,n)
                    return bytes([x[0] ^ next(counter)])+x[1:] if a==addr else x
                cp.side_effect = changing
                self.assertEqual(plan()['state'], 'UNKNOWN')
            cp.side_effect = lambda h,t,a,n: read(a,n)
            for key in ('writing1','writing2','pending1','pending2','pending_pseudo','writing_pseudo','user_af','s2','raw_free_mp','raw_free'):
                cp.reset_mock()
                fields[key] += 1
                self.assertEqual(plan()['state'], 'UNKNOWN')
                cp.assert_not_called()
                fields[key] -= 1
            fields['raw_max'] = 28
            self.assertEqual(plan()['state'], 'UNKNOWN')
            fields['raw_max'] = 24
            values[0x154c110] = 1
            self.assertEqual(plan()['state'], 'UNKNOWN')
            values[0x154c110] = 0
            cp.reset_mock()
            rec_guard.return_value = dict(state='REC')
            self.assertEqual(plan()['state'], 'UNKNOWN')
            cp.assert_not_called()
            rec_guard.return_value = dict(state='STBY')
            sequence = iter((1,2))
            cp.side_effect = lambda h,t,a,n: next(sequence).to_bytes(4,'little') if a==0x11f706c else read(a,n)
            self.assertEqual(plan()['state'], 'UNKNOWN')
            cp.side_effect = lambda *args: b''
            with self.assertRaises(RuntimeError):
                plan()

    def test_plan_code_mismatch(self):
        with self.assertRaises(RuntimeError):
            photo._plan_code(lambda addr,n: bytes(n))

    def test_rec_compatible(self):
        self.fields = [(leaf, cell, 4, struct.pack('<5I', a, 0x91150000, b, c, 0xd65f03c0))
                       for leaf, cell, a, b, c in rec.REC_FIELDS]
        self.values = [0, 0, 1, 1]
        self.assertEqual(self.sample(rec.rec_sample)['state'], 'STBY')
        self.values = [1, 1, 1, 0]
        self.assertEqual(self.sample(rec.rec_sample)['state'], 'REC')


if __name__ == '__main__':
    unittest.main()
