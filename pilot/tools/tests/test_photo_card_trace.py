import unittest
from photo_card_trace import sessions


BEGIN = 'PRETRACE BEGIN start_us=1200 v=2'
HALF = 'KEY 0 HALF LOCK=1 CAP=0'
FULL = 'KEY 10 FULL LOCK=1 CAP=1'
UP = 'KEY 100 RELEASE LOCK=0 CAP=0'
END = 'END 800000 full=1 B=1 gaps=0 dropped=0'
B = 'B 12 48 15 3 1 1 0 0 0 0 0 0/0/0 1/0/0 0/1/1 2 0 0 0 0'


class CardTraceTest(unittest.TestCase):
    def test_after_release_and_pre_press_are_not_full(self):
        rows = [BEGIN, HALF, B.replace('12 48', '0 16'), FULL, B, UP,
                B.replace('12 48 15', '140 0 77'), END.replace('B=1', 'B=3')]
        report, = sessions(rows)
        self.assertTrue(report['closed'])
        self.assertEqual(report['raw_before_full'], [[0, 2, 0]])
        self.assertEqual([s['seq'] for s in report['sequences']], [15])
        self.assertEqual(report['full_B'], 1)

    def test_distinct_sequences_and_reset(self):
        report, = sessions([BEGIN, FULL, B, 'Q 30 48 15 13 13', 'GAP_B 30 GAP_CYCLE',
                            'Q 50 48 15 1 1', 'Q 70 48 19 3 3', UP, END.replace('gaps=0', 'gaps=3')])
        self.assertEqual([s['seq'] for s in report['sequences']], [15, 15, 19])
        self.assertEqual(report['full_Q'], 3)
        self.assertEqual(report['full_B'], 1)
        self.assertEqual(report['gaps'], 3)

    def test_v1_and_v2_and_truncated(self):
        a, b = sessions([BEGIN.replace('v=2', 'v=1'), HALF, FULL, B, UP, END,
                         BEGIN, HALF, 'P 0 3 1', 'P 3 1 0'])
        self.assertIsNone(a['pseudo_peak'])
        self.assertTrue(a['closed'])
        self.assertFalse(b['closed'])
        self.assertEqual(b['pseudo_peak'], 3)
        self.assertTrue(b['pseudo_busy'])

    def test_do_not_accept_dropped_data_or_malformed_samples(self):
        for bad in (B[:-2], B.replace('48', '16'), B.replace('12 48', '9 48')):
            with self.assertRaises(ValueError):
                list(sessions([BEGIN, FULL, bad, UP, END]))
        for footer in (END.replace('dropped=0', 'dropped=1'), END.replace('B=1', 'B=2')):
            report, = sessions([BEGIN, FULL, B, UP, footer])
            self.assertFalse(report['closed'])

    def test_v3_split_on_cap_not_lock_and_keep_unsync_separate(self):
        rows = [BEGIN.replace('v=2','v=3'), HALF, FULL, B,
                'REC 13 AP_BEFORE MEDIA 8 0 0 0 1 0 0 0 1',
                'UNSYNC 14 4 2 1 0 1 0 1 0', 'KEY 15 HALF LOCK=1 CAP=0',
                FULL.replace('10','20'), 'Q 21 48 15 2 2', UP,
                'DRAIN 800000 200000 24 4 2 2', END.replace('full=1','full=2')]
        report, = sessions(rows)
        self.assertTrue(report['closed'])
        a, b = report['presses']
        self.assertEqual((a['held_us'],b['held_us']), (5,80))
        self.assertEqual((a['B'], b['B'], a['Q'], b['Q']), (1,0,0,1))
        self.assertEqual([s['press'] for s in report['sequences']], [1,2])
        self.assertEqual(a['unsync_peak_delta'],2)
        self.assertIsNone(b['unsync_peak_delta'])
        self.assertEqual(report['rec'][0]['passes'], [[0,0,0,1]]*2)
        self.assertEqual(report['drain']['alloc'],4)

    def test_v4_isolated_counter(self):
        rows = [BEGIN.replace('v=2','v=4'), FULL, 'REC 11 AP_BEFORE RANGE 8 2 0 1 1 2 0 1 1']
        report, = sessions(rows + ['X 12 33 17 17', UP])
        self.assertEqual(report['isolated'], [[12,33,17,17]])
        self.assertFalse(report['sequences'] or report['closed'] or report['full_B'])
        with self.assertRaises(ValueError):
            list(sessions(rows[:2] + ['X 12 33 17 17']))

    def test_v3_balanced_cumulative_drain(self):
        rows = [BEGIN.replace('v=2','v=3'), FULL, B, UP]
        report, = sessions(rows + ['DRAIN 800000 200000 24 84 0 84', END])
        self.assertTrue(report['closed'])
        self.assertEqual(report['drain']['alloc'], 84)
        for bad in ('24 84 0 83', '0 84 0 84'):
            with self.assertRaises(ValueError):
                list(sessions(rows + ['DRAIN 800000 200000 ' + bad, END]))

    def test_v3_unverified_tail_and_bad_rows(self):
        rows = [BEGIN.replace('v=2','v=3'),FULL,B,UP]
        report, = sessions(rows+[END])
        self.assertFalse(report['closed'])
        for bad in ('DRAIN 800000 300000 24 4 2 2','DRAIN 800000 200000 24 4 2 1',
                    'REC 120 AP_BEFORE TORN 8 0 0 0 0', 'UNSYNC 400 2 1 1 1'):
            with self.assertRaises(ValueError):
                list(sessions(rows+[bad,END]))

    def test_v2_unsync_is_not_joint_evidence(self):
        report, = sessions([BEGIN, FULL, 'UNSYNC 12 raw=8/2 pending=4/0 write=1/0 encode=1 db=0',
                            UP, END.replace('B=1', 'B=0')])
        self.assertEqual(report['presses'][0]['unsync_peak_delta'],6)
        self.assertFalse(report['sequences'])
