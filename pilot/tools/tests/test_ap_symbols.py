"""Regression checks for the offline FX30 symbol catalog (no device or firmware required)."""

import os
import sqlite3
import unittest
from pathlib import Path

import ap_symbols as a
from ap_symbols_elf import Elf, sections_address
from ap_symbols_query import VIEWS, search


class OfflineTests(unittest.TestCase):
    def test_sections(self):
        self.assertEqual(sections_address(0x5010, [(0x5000, 0x20, 0x110)]), 0x120)
        self.assertIsNone(sections_address(0x5020, [(0x5000, 0x20, 0x110)]))
        self.assertRaises(ValueError, Elf, bytes(64))

    def test_bl(self):
        self.assertEqual(a.branch(0x100, 0x97FFFFFE), 0xF8)
        self.assertEqual(a.branch(0x100, 0x94000004), 0x110)
        self.assertIsNone(a.branch(0x100, 0x14000004))

    def test_page(self):
        self.assertEqual(a.page(0x2344, 0xF0FFFFE1), 0x1000)
        self.assertEqual(a.page(0x2344, 0x90000000), 0x2000)

    def test_abi(self):
        self.assertEqual(a.demangle(["_Z3foov", "plain"]), ["foo()", "plain"])
        self.assertEqual(a.meta_kind("_ZTVN10__cxxabiv120__si_class_type_infoE"), "si")
        self.assertIsNone(a.meta_kind("_ZTVN10__cxxabiv119__pointer_type_infoE"))
        self.assertRaises(ValueError, a.kernel_symbols, bytes(128))

    def test_slot_boundary(self):
        ptr = {0x10: 0x100, 0x18: 0x104, 0x28: 0x1110, 0x30: 0x108}
        self.assertEqual(
            list(a.slots(0x10, ptr, {}, {0x20}, lambda x: 0x100 <= x < 0x200)),
            [(0x10, 0x100, None), (0x18, 0x104, None)],
        )

    def test_null_slots(self):
        rows = list(a.slots(0, {}, {16: "__cxa_pure_virtual"}, set(), lambda _: False, bytes(24)))
        self.assertEqual(rows, [(0, None, None), (8, None, None), (16, None, "__cxa_pure_virtual")])
        self.assertFalse(list(a.slots(0, {}, {}, set(), lambda _: False, bytes(24))))

    def test_literal_search(self):
        db = sqlite3.connect(":memory:")
        try:
            db.executescript(
                "create table name_search(path,evidence,file_offset,name); insert into name_search values('a','test',0,'A_B'),('b','test',0,'aXb');"
            )
            self.assertEqual(list(search(db, "names", "a_b", "", -1)), [("a", "test", 0, "A_B")])
            self.assertEqual(list(search(db, "names", "' OR 1=1", "", -1)), [])
        finally:
            db.close()


@unittest.skipUnless(os.environ.get("FX30_STOCK_DB"), "optional private catalog")
class StockTests(unittest.TestCase):
    def setUp(self):
        path = Path(os.environ["FX30_STOCK_DB"]).resolve()
        self.db = sqlite3.connect(path.as_uri() + "?mode=ro", uri=True)
        self.addCleanup(self.db.close)

    def test_catalog(self):
        for view in VIEWS:
            self.assertIsNotNone(search(self.db, view, "", "", 1).fetchone(), view)
        for table, total in [
            ("objects", 590),
            ("symbols", 230675),
            ("cp_function_index", 78504),
            ("kernel_symbols", 41265),
            ("model_settings", 5407),
        ]:
            self.assertEqual(self.db.execute("select count(*) from " + table).fetchone()[0], total)

    def test_guarded_prologue(self):
        row = self.db.execute(
            "select file_offset,qualified_candidates,class_candidates from function_map where path='usr/lib/appFw.so' and image_va='0x2dcd004'"
        ).fetchone()
        self.assertEqual(
            row, ("0x2dcd004", "model::sequence_touch_tracking::run", "model::sequence_touch_tracking")
        )
        self.assertEqual(
            self.db.execute(
                "select slot_off,target_off from virtual_methods where class_name='model::sequence_touch_tracking' and idx=2"
            ).fetchone(),
            (0x46E7848, 0x2DCD004),
        )

    def test_domains(self):
        self.assertEqual(
            self.db.execute(
                "select count(*) from function_map where format='REL' and image_va is not null"
            ).fetchone()[0],
            0,
        )
        self.assertEqual(
            self.db.execute(
                "select image_va from function_map where format='av-cam' and file_offset='0x58'"
            ).fetchone()[0],
            "0xffffffc001000058",
        )
        self.assertEqual(
            self.db.execute(
                "select image_va from function_map where format='cp' and file_offset='0x0'"
            ).fetchone()[0],
            "0x00108000",
        )


if __name__ == "__main__":
    unittest.main()
