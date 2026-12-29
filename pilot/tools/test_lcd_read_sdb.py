"""Offline display fixtures. No socket, firmware dump, or device required."""
import hashlib
import struct
import unittest
from unittest.mock import patch

import lcd_read_sdb as lcd


class DisplayTest(unittest.TestCase):
    def setUp(self):
        self.ap = dict(zip((a for a, _ in lcd.AP_CELLS), [1, 2, 2, 0, 0]))
        self.cp = {}
        self.cp[0x15862D0] = struct.pack('<5I', 1, 3, 3, 3, 3)
        for i in range(5):
            self.cp[0x1D69B78+i*0xA8] = struct.pack('<4I', *((8, 0, 0, 0) if i else (48, 48, 1, 1)))
            self.cp[0x1D9A344+i*0xC4] = struct.pack('<2I', 100, 0)
            self.cp[0x1D9A708+i*8] = struct.pack('<I', 7 if i else 0)
        self.source = bytearray(0x82BC)
        self.source[0x82AC:0x82AE] = b'\x01\x01'
        self.source[0x53E6] = 1
        self.source[0x54D4+21] = 81
        struct.pack_into('<3h', self.source, 0x82AC+6, 512, 512, 512)
        struct.pack_into('<9h', self.source, 0x54D4, 512, 0, 0, 0, 512, 0, 0, 0, 512)
        for c in range(3):
            curve = [0] + [i*26+c for i in range(1, 48)] + [1280]
            struct.pack_into('<49H', self.source, 0x552A+c*0x70, *curve)
        self.wait = lambda: None

    def read_cp(self, address, size):
        self.assertEqual((address % 4, size % 4), (0, 0))
        if address >= 0x1D69EE8 and address < 0x1D69EE8+len(self.source):
            off = address-0x1D69EE8
            return bytes(self.source[off:off+size])
        raw = self.cp[address]
        self.assertEqual(len(raw), size)
        return raw

    def collect(self, states=('STBY', 'STBY')):
        states = iter(states)
        def read_ap(address, size):
            return self.ap[address].to_bytes(size, 'little')
        return lcd.observe(read_ap, self.read_cp, lambda: next(states), self.wait)

    def test_h1_to_h5(self):
        self.cp[0x1D69B78] = struct.pack('<4I', 48, 48, 0, 0)
        h1 = self.collect()
        self.assertFalse(h1['channel0_active'])
        self.cp[0x1D69B78] = struct.pack('<4I', 48, 48, 1, 1)
        self.cp[0x1D9A708] = struct.pack('<I', 2)
        h2 = self.collect()
        self.assertTrue(h2['channel0_active'])
        self.assertEqual(h2['source_digest'], h1['source_digest'])
        self.assertEqual([c[1] for c in h2['curves']], [26, 27, 28])
        self.ap[0x83219FC] = 4
        self.source[0x552A+2] += 1
        h3 = self.collect()
        self.assertEqual(h3['manual_step'], 2)
        self.assertNotEqual(h3['source_digest'], h2['source_digest'])
        self.ap[0x83219FC] = 2
        self.source[0x552A+2] -= 1
        h4 = self.collect()
        self.assertEqual(h4, h2)
        h5 = self.collect()  # Same bytes after unplug, no inferred HDMI status.
        self.assertEqual(h5['outputs'][0]['extra'], 2)
        self.assertNotIn('hdmi', h5)
        self.ap[0x832097C] = 2
        self.assertIsNone(self.collect()['manual_step'])

    def test_change_or_rec_drops_sample(self):
        for states in [('REC',), ('UNKNOWN',), ('STBY', 'REC')]:
            with self.assertRaisesRegex(RuntimeError, 'STBY'):
                self.collect(states)
        self.wait = lambda: self.ap.update({0x83219FC: 3})
        with self.assertRaisesRegex(RuntimeError, 'unstable'):
            self.collect()
        self.wait = lambda: self.cp.update({0x1D9A708: struct.pack('<I', 2)})
        with self.assertRaisesRegex(RuntimeError, 'unstable'):
            self.collect()

    def test_unknown_path_gate_and_curve(self):
        self.cp[0x1D9A344] = struct.pack('<2I', 100, 1)
        with self.assertRaisesRegex(RuntimeError, 'selector'):
            self.collect()
        self.cp[0x1D9A344] = struct.pack('<2I', 100, 0)
        self.source[0x82AC+13] = 1
        with self.assertRaisesRegex(RuntimeError, 'gate'):
            self.collect()
        self.source[0x82AC+13] = 0
        self.source[0x552A+0x70+4] = 0
        with self.assertRaisesRegex(RuntimeError, 'curve'):
            self.collect()

    def test_only_transformed_inputs_contribute_to_calibration_digest(self):
        first = self.collect()
        self.source[0x552A+98] ^= 1  # Padding after the first channel.
        changed = self.collect()
        self.assertNotEqual(first['source_digest'], changed['source_digest'])
        self.assertEqual(first['calibration_digest'], changed['calibration_digest'])
        self.source[0x552A+2] += 1
        self.assertNotEqual(first['calibration_digest'], self.collect()['calibration_digest'])
        struct.pack_into('<h', self.source, 0x54D4, 1024)
        with self.assertRaisesRegex(RuntimeError, 'matrix'):
            self.collect()

    def test_separate_auxiliary_stage_and_unsupported_branch(self):
        before = self.collect()
        struct.pack_into('<9H3B', self.source, 0x54FA, *range(12))
        after = self.collect()
        self.assertEqual(after['auxiliary'], tuple(range(12)))
        self.assertEqual(before['source_digest'], after['source_digest'])
        self.wait = lambda: self.source.__setitem__(0x550E, 21)
        with self.assertRaisesRegex(RuntimeError, 'unstable'):
            self.collect()
        self.wait = lambda: None
        self.cp[0x1D9A708] = struct.pack('<I', 3)
        with self.assertRaisesRegex(RuntimeError, 'path'):
            self.collect()

    def test_static_pages_are_not_current_scene(self):
        base = 0x7000000000
        # MenuUI redirects the page table but never changes the static entries.
        data = {0x46FA2E8: struct.pack('<Q', 0x7770012340),
                0x4709040: struct.pack('<Q', base + 0x788A370),
                0x47C76E8: struct.pack('<Q', base + 0x44190A0)}
        for sid, name, pf, cf, pv, cv, pr, cr, code_hash in lcd.SCREENS:
            data[0x3D37850+0x58*sid] = struct.pack('<QQ', base+pf, base+cf)
            traits = ((2, 3, 1, 0, 2, 1, 157, 0, 0, 0, 1) if sid else
                      (0, 3, 0, 1, 1, 0, 158, 0, 0, 0, 0))
            data[0x3D37850+0x58*sid+32] = struct.pack('<12I', sid, *traits)
            for vtable, rtti in ((pv, pr), (cv, cr)):
                data[vtable-8] = struct.pack('<Q', base+rtti)
            data[pf] = data[cf] = bytes(40)
        def read(a, n):
            self.assertEqual(n, len(data[a]))
            return data[a]
        with self.assertRaisesRegex(RuntimeError, 'factory'):
            lcd.verify_screens(read)
        rows = [(*row[:-1], hashlib.sha256(bytes(80)).hexdigest()) for row in lcd.SCREENS]
        with patch.object(lcd, 'SCREENS', rows):
            result = lcd.verify_screens(read)
            self.assertEqual([r['id'] for r in result], [0, 0x20, 0x23, 0x25])
            self.assertTrue(all('active' not in r for r in result))
            data[0x46FA2E8] = struct.pack('<Q', base + 0x3D37850)
            self.assertEqual(lcd.verify_screens(read), result)
            for anchor in (0x4709040, 0x47C76E8):
                saved = data[anchor]
                data[anchor] = struct.pack('<Q', struct.unpack('<Q', saved)[0] + 4096)
                with self.assertRaisesRegex(RuntimeError, 'relocation'):
                    lcd.verify_screens(read)
                data[anchor] = saved
            offset = 0x3D37850+0x58*0x23+32
            saved = data[offset]
            data[offset] = bytes(48)
            with self.assertRaisesRegex(RuntimeError, 'screen traits'):
                lcd.verify_screens(read)
            data[offset] = saved
            data[0x440EBC0-8] = data[0x440EB78-8]
            with self.assertRaisesRegex(RuntimeError, 'RTTI'):
                lcd.verify_screens(read)
            data[0x3D37850+0x58*0x20] = data[0x3D37850+0x58*0x23]
            with self.assertRaisesRegex(RuntimeError, 'screen table'):
                lcd.verify_screens(read)

    def test_ap_view_candidates_not_proof_of_private_output(self):
        # FX30 6.01, manual brightness 0, no HDMI. Media/content fields
        # were identical in live still and P1; they cannot identify playback.
        live = dict(screen_type_layout=0, screen_type_layout_detail=3, screen_type_output_device=1,
                    screen_type_apo=0, screen_type_exclusion=0, screen_type_kikilog=1,
                    screen_type_menu_open=0, playback_preview_state=0,
                    playback_status=0, system_mode=2, system_mode_option=0, playback_without_media=1,
                    playback_slideshow_status=1, playback_error_content=1, playback_transition_state=0,
                    hdmi_connect_state=0, content_info_content_type_for_exclusion=0, display_output=1,
                    display_output_forced_state=0)
        photo = dict(live, screen_type_layout=2, screen_type_output_device=0, screen_type_apo=1,
                     screen_type_kikilog=2, screen_type_menu_open=1, system_mode=4, playback_status=1)
        self.assertEqual(set(live), {row[-1] for row in lcd.VIEW_FIELDS})
        for key in live:
            if live[key] != photo[key]:
                self.assertEqual(lcd.view_candidate(dict(photo, **{key: live[key]})), 'unknown', key)
        no_media = dict(live, playback_without_media=0, playback_error_content=0,
                        content_info_content_type_for_exclusion=4)
        # P4 movie standby: only system_mode changed in AP. CP extra=2
        # even though the independent AP HDMI model still says disconnected.
        movie = dict(live, system_mode=3)
        before = self.collect()
        self.cp[0x1D9A708] = struct.pack('<I', 2)
        after = self.collect()
        self.assertEqual(after['outputs'][0]['extra'], 2)
        self.assertEqual(after['calibration_digest'], before['calibration_digest'])
        self.assertEqual(after['source_digest'], before['source_digest'])
        for state, expected in [(live, 'live_still'), (no_media, 'live_still'),
                                (movie, 'live_movie'), (photo, 'single_photo')]:
            self.assertEqual(lcd.view_candidate(state), expected)
            for key in ('hdmi_connect_state', 'display_output_forced_state', 'playback_transition_state',
                        'system_mode_option', 'playback_preview_state', 'screen_type_exclusion'):
                self.assertEqual(lcd.view_candidate(dict(state, **{key: 1})), 'unknown', key)
            for key in ('screen_type_output_device', 'display_output'):
                self.assertEqual(lcd.view_candidate(dict(state, **{key: 2})), 'unknown', key)
            for key in state:
                self.assertEqual(lcd.view_candidate(dict(state, **{key: 0xffffffff})), 'unknown', key)
        # P2 thumbnail index: only playback_status changed among the 19 AP fields.
        index = dict(photo, playback_status=2)
        self.assertEqual(lcd.view_candidate(index), 'unknown')
        # P3 stock MENU from still shooting retains system_mode=2, playback_status=0.
        menu = dict(live, screen_type_layout=3, screen_type_output_device=0,
                    screen_type_apo=1, screen_type_exclusion=1, screen_type_kikilog=3,
                    screen_type_menu_open=2)
        self.assertEqual(lcd.view_candidate(menu), 'unknown')
        for changes in [dict(system_mode=5), dict(playback_error_content=0),
                        dict(content_info_content_type_for_exclusion=1), dict(playback_slideshow_status=0),
                        dict(screen_type_kikilog=3), dict(playback_without_media=0), dict(display_output=2)]:
            self.assertEqual(lcd.view_candidate(dict(photo, **changes)), 'unknown', changes)

    def test_ap_view_descriptor_and_two_complete_samples(self):
        data = {}
        for key, desc, cell, _, name in lcd.VIEW_FIELDS:
            data[desc] = struct.pack('<IIQQQQ', key, 0, 1, 98765, cell-0x8220540, 4)
            data[cell] = bytes(4)
        def read(a, n):
            self.assertEqual(n, len(data[a]))
            return data[a]
        lcd.verify_view_fields(read)
        with patch.object(lcd, '_read_verified', side_effect=lambda h, t, f, fn: fn(read)), \
             patch.object(lcd, 'verify') as verify, patch.object(lcd.time, 'sleep'), \
             patch.object(lcd, 'cp_read', side_effect=AssertionError('unexpected CP read')), \
             patch.object(lcd, 'rec_sample', side_effect=AssertionError('unexpected REC read')):
            result = lcd.sample('offline', '', view_only=True)
            verify.assert_called_once_with(read, lcd.AP_CODE, lcd.AP_HASH)
            self.assertEqual(set(result), {'ap_view'})
        self.assertEqual(lcd.observe_view(read, lambda: None)['candidate'], 'unknown')
        with self.assertRaisesRegex(RuntimeError, 'unstable'):
            lcd.observe_view(read, lambda: data.update({0x82310e0: struct.pack('<I', 1)}))
        data[0x4a4ac70] = data[0x4a4afe0]
        with self.assertRaisesRegex(RuntimeError, 'playback_status'):
            lcd.verify_view_fields(read)

    def test_firmware_preimage(self):
        read = lambda a, n: bytes(n)
        for sections, digest in [(lcd.AP_CODE, lcd.AP_HASH), (lcd.CP_CODE, lcd.CP_HASH)]:
            with self.assertRaisesRegex(RuntimeError, 'mismatch'):
                lcd.verify(read, sections, digest)
            lcd.verify(read, sections, hashlib.sha256(bytes(sum(n for _, n in sections))).hexdigest())


if __name__ == '__main__':
    unittest.main()
