"""Static regression checks for the FX30 6.01 R7 Open Gate 25p/50p data.

No camera, USB, QEMU, or service session is used.  These tests pin the
generated transaction layout and the profile/quality wiring that selects
XAVC S 4K PAL 25p/50p.
"""

import hashlib
import itertools
import re
import tempfile
import unittest
from pathlib import Path


def setUpModule():
    # This suite pins R7 source strings, not the current modular RAMFX engine.
    global R7, MENU, FEATURES
    try:
        from .ramfx_test_archive import extract_fixture
    except ImportError:
        from ramfx_test_archive import extract_fixture
    tmp = tempfile.TemporaryDirectory()
    unittest.addModuleCleanup(tmp.cleanup)
    extract_fixture(tmp.name, '8188cf6695062c847bdeb667615ea20702930402', 'ramfx/r7-candidate')
    R7 = Path(tmp.name) / 'ramfx' / 'r7-candidate'
    MENU = R7 / 'modules' / 'menu'
    FEATURES = R7 / 'modules' / 'features'


def unpacked():
    source = (MENU / "og4-data.h").read_text()
    ap, lm, end = map(int, re.search(r"enum \{ AP=(\d+), LM=(\d+), END=(\d+) \};", source).groups())
    packed = bytes(map(int, re.search(r"packed\[\]=\{(.*)\};", source).group(1).split(",")))
    raw = bytearray()
    i = 0
    while i < len(packed):
        b = packed[i]
        i += 1
        if b != 255:
            raw.append(b)
            continue
        if i == len(packed):
            raise AssertionError("truncated compression escape")
        n = packed[i]
        i += 1
        if not n:
            raw.append(255)
            continue
        distance = packed[i] + 256 * packed[i + 1]
        i += 2
        for _ in range(n):
            raw.append(raw[-distance])
    if len(raw) != end:
        raise AssertionError((len(raw), end))
    rows = []
    p = ap
    while p < end:
        is_lm = p >= lm
        address = int.from_bytes(raw[p:p + 4], "little")
        length = raw[p + 4]
        changed_kind = raw[p + 5]
        p += 6
        stock = bytes(raw[p:p + length])
        p += length
        changed = bytes(raw[p:p + length]) if changed_kind else b""
        p += length if changed_kind else 0
        rows.append((address, length, changed_kind, stock, changed, is_lm))
    if p != end:
        raise AssertionError("row parser did not end at END")
    return ap, lm, end, rows


class Og4Data50pTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.ap, cls.lm, cls.end, cls.rows = unpacked()

    def test_native_601_50p_input_is_pinned(self):
        data = (R7 / "expected_mp_ogfile50p_fx30_v1.h").read_bytes()
        self.assertEqual(len(data), 118923)
        self.assertEqual(hashlib.sha256(data).hexdigest(), "b12fbe9e38f8f47a9c94fc409dda2d2ac0fd7318cbc2344b9ed213738962293c")

    def test_layout_and_capacity(self):
        self.assertEqual((self.ap, self.lm, self.end), (14314, 20184, 20760))
        self.assertEqual(len(self.rows), 549)
        self.assertEqual(sum(not row[5] for row in self.rows), 506)
        self.assertEqual(sum(row[5] for row in self.rows), 43)
        self.assertEqual(sum(row[2] for row in self.rows), 499)
        self.assertLess(sum(row[2] for row in self.rows), 560)

    def test_av_window_and_no_overlaps(self):
        av_rows = [row for row in self.rows if not row[5]]
        self.assertTrue(all(0x390000 <= row[0] and row[0] + row[1] <= 0x3CF000 for row in av_rows))
        self.assertEqual(sum(row[2] and row[0] >= 0x3CE000 for row in av_rows), 19)
        for is_lm in (False, True):
            intervals = sorted((row[0], row[0] + row[1]) for row in self.rows if row[5] == is_lm)
            overlaps = [(a, b, c, d) for (a, b), (c, d) in itertools.pairwise(intervals) if c < b]
            self.assertEqual(overlaps, [])

    def test_50p_encoder_superset_markers(self):
        lm = [row for row in self.rows if row[5]]
        self.assertTrue(any(row[:5] == (0x2CB216, 2, 1, b"\x70\x08", b"\x00\x0a") for row in lm))
        self.assertTrue(any(row[:5] == (0x21FF68, 4, 1, bytes.fromhex("060e8152"), bytes.fromhex("06408152")) for row in lm))
        self.assertTrue(any(row[:5] == (0x2200A0, 4, 1, bytes.fromhex("060e8152"), bytes.fromhex("06408152")) for row in lm))

    def test_nrt_and_playback_rows_are_present(self):
        lm = [row for row in self.rows if row[5]]
        self.assertEqual(sum(0x250000 <= row[0] < 0x251000 for row in lm), 17)
        self.assertTrue(any(row[0] == 0x22234C and not row[2] for row in lm))
        self.assertTrue(any(row[0] == 0x22236C and not row[2] for row in lm))
        self.assertTrue(any(row[:5] == (0x22235C, 4, 1, bytes.fromhex("01c08352"), bytes.fromhex("01e08152")) for row in lm))
        self.assertTrue(any(row[:5] == (0x222360, 4, 1, bytes.fromhex("011ca272"), bytes.fromhex("0140a172")) for row in lm))
        self.assertTrue(any(row[:5] == (0x17FEBC, 4, 1, bytes.fromhex("e0179f1a"), bytes.fromhex("e0379f1a")) for row in lm))


class Og4Profile50pTests(unittest.TestCase):
    def test_profile_accepts_only_evidenced_pal_profiles(self):
        source = (MENU / "og4-profile.c").read_text()
        self.assertIn("quality25[]={22,18,14},quality50[]={8,13},qualityhs50[]={12,21,26}", source)
        self.assertIn("if(format==7){", source)
        self.assertIn("s->rate=get(0x1de72f4);", source)
        self.assertIn("s->qget=0x1de77a4;s->qset=0x1e4a55c;s->count=2", source)
        self.assertIn("s->qget=0x1de781c;s->qset=0x1e4a4e0;s->count=3", source)
        self.assertIn("if(format==6){", source)
        self.assertIn("s->rate=get(0x1de727c);", source)
        self.assertIn("if(s->rate!=1)return -74;", source)
        self.assertIn("s->qget=0x1de763c;s->qset=0x1e4a6d0;s->count=3", source)
        self.assertIn("return -73;", source)

    def test_quality_and_menu_contain_og_50p(self):
        quality = (FEATURES / "quality.c").read_text()
        menu = (MENU / "native-menu.c").read_text()
        messages = (FEATURES / "og.c").read_text()
        self.assertIn('{OG,S4K,PAL,RATE50,&s50,"OG S 4K 50p Quality"}', quality)
        self.assertIn('{OG,HS4K,PAL,RATE50,&hs50og,"OG HS 4K 50p Quality"}', quality)
        self.assertIn('static const struct table hs50og', quality)
        self.assertIn('ROW(1,12,0x1e2e9b8,"150M 4:2:0 10bit")', quality)
        self.assertIn('ROW(3,21,0x1e2e948,"75M 4:2:0 10bit")', quality)
        self.assertIn('ROW(4,26,0x1e2e910,"45M 4:2:0 10bit")', quality)
        hs50og = quality[quality.index('static const struct table hs50og'):quality.index('static const struct table hd50')]
        self.assertNotIn('200M 4:2:2', hs50og)
        self.assertNotIn('100M 4:2:2', hs50og)
        self.assertIn("v.region==1 && ((v.format==7 && (v.rate==1 || v.rate==3)) || (v.format==6 && v.rate==1))", menu)
        self.assertIn('Set native 25p/50p first', messages)
        self.assertIn('Set XAVC S/HS 4K first', messages)
        self.assertIn('ramfx_og57_selected() ? "5.7K OG" : "4K OG"', messages)

    def test_native_setter_guard_hooks_format_and_4k_rates(self):
        guard = (MENU / "og4-native-guard.c").read_text()
        profile = (MENU / "og4-profile.c").read_text()
        build = (R7 / "build-camera.sh").read_text()
        self.assertIn('og4-native-guard.c', build)
        self.assertIn('{0x43afa88,0x399,0x1de69f4,0x1e34a58,0x1e2f748,hook_format_set', guard)
        self.assertIn('{0x43dd5a8,0x39c,0x1de727c,0x1e498ec,0x1e2f4a8,hook_hs4k_rate_set', guard)
        self.assertIn('{0x43d7398,0x39d,0x1de72f4,0x1e49870,0x1e2f2b0,hook_s4k_rate_set', guard)
        self.assertIn('{0x43f6b30,0x3a4,0x1de763c,0x1e4a6d0,0x1e2e8a0,hook_hs50_quality_set', guard)
        self.assertIn('return value==12 || value==21 || value==26;', guard)
        self.assertIn('return value==1 || value==3;', guard)
        self.assertIn('if(armed && !rate_allowed(value)){', guard)
        self.assertIn('if(armed && value!=format_value()){', guard)
        self.assertIn('hook->active=1;', guard)
        self.assertIn('int rc=writeptr(slot,(uintptr_t)hook->replacement);', guard)
        self.assertIn('if(restore_failed)armed=1;', guard)
        self.assertLess(profile.index('ramfx_og4_guard_apply(fw)'), profile.index('ramfx_og4_candidate_select(1)'))
        self.assertLess(profile.index('int rc=ramfx_og4_candidate_select(0);'), profile.rindex('if(ramfx_og4_guard_restore())return -86;'))
        self.assertIn('if(rc==-2)return -81;', profile)
        messages = (FEATURES / "og.c").read_text()
        self.assertIn('case -85: return "OG guard unavailable";', messages)
        self.assertIn('case -86: return "OG guard restore failed";', messages)


class Og57Tests(unittest.TestCase):
    def test_og57_blob_structure(self):
        import re as re2
        src = (MENU / "og57-data.h").read_text()
        ap, lm, end = map(int, re2.search(r"enum \{ AP57=(\d+), LM57=(\d+), END57=(\d+) \};", src).groups())
        self.assertEqual((ap, lm, end), (14314, 19850, 20854))
        arr = re2.search(r"packed57\[\]=\{([^}]*)\};", src)[1]
        packed = bytes(int(x) for x in arr.split(",") if x.strip())
        raw = bytearray()
        i = 0
        while i < len(packed):
            b = packed[i]; i += 1
            if b == 255:
                n = packed[i]; i += 1
                if n == 0:
                    raw.append(255); continue
                dist = packed[i] + 256*packed[i+1]; i += 2
                for _ in range(n):
                    raw.append(raw[-dist])
            else:
                raw.append(b)
        self.assertEqual(len(raw), end)

    def test_og57_menu_and_guard(self):
        menu = (MENU / "native-menu.c").read_text()
        guard = (MENU / "og4-native-guard.c").read_text()
        profile = (MENU / "og4-profile.c").read_text()
        live = (MENU / "og4-live.c").read_text()
        self.assertIn('"OG: 5.7K 25p (test)", ACT_OG_MODE, 2', menu)
        self.assertIn("ramfx_og_select_profile(app_base, RAMFX_OG_57K)", menu)
        self.assertIn("if(ramfx_og57_selected())return value==3;", guard)
        self.assertIn("int ramfx_og_apply57(int enable){return apply_impl(enable,1);}", profile)
        self.assertIn("if(ramfx_og57_selected())return -73;", profile)
        self.assertIn("ramfx_og57_select(want57)", profile)
        self.assertIn("#include \"og57-data.h\"", live)
        self.assertIn("static const u8 *sel_packed(void){return og57_sel?packed57:packed;}", live)

    def test_og57_l57_table(self):
        inc = (MENU / "og-l57.inc").read_text()
        for frag in [
            "{0x04, {0x00,0x0f,0x70,0x08}, {0x80,0x16,0x00,0x0f}}",
            "{0x08, {0xd9,0x02,0x00,0x00}, {0x3f,0x04,0x00,0x00}}",
            "{0x30, {0,0,0,0}, {3,0,0,0}}",
            "{0x08, {0x46,0x04,0x00,0x00}, {0x3f,0x04,0x00,0x00}}",
            "{0x0c, {0x88,0x8c,0x0b,0x02}, {0x60,0x8d,0x0b,0x02}}",
        ]:
            self.assertIn(frag, inc)
        output = (MENU / "og-output-cp.c").read_text()
        self.assertIn("ramfx_og57_selected()?l57_run(d,apply):l16_run(d,apply)", output)


if __name__ == "__main__":
    unittest.main()

