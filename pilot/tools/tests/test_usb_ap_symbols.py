"""Read-only cross-check against the private stock FX30 symbol catalog."""
import os
import sqlite3
import unittest
from pathlib import Path


@unittest.skipUnless(os.environ.get("FX30_STOCK_DB"), "optional private catalog")
class UsbApSymbols(unittest.TestCase):
    def setUp(self):
        path = Path(os.environ["FX30_STOCK_DB"]).resolve()
        self.db = sqlite3.connect(path.as_uri() + "?mode=ro", uri=True)
        self.addCleanup(self.db.close)
        self.app, = self.one("SELECT obj FROM objects WHERE path=? AND sha256=?", "usr/lib/appFw.so",
                             "72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883")

    def one(self, query, *args):
        rows = self.db.execute(query, args).fetchall()
        self.assertEqual(len(rows), 1, (query, args))
        return rows[0]

    def target(self, obj, site):
        return self.one("SELECT target_off FROM calls_xrefs WHERE obj=? AND site_off=? AND method='BL'",
                        obj, site)[0]

    def test_host_model_consumer(self):
        fields = [
            (0x247, "usb_host_running", 0x8230768, 4, 0x27F1508, 0x2931E80),
            (0x1380, "usb_host_function", 0x8761908, 4, 0x27F1510, 0x294EB30),
            (0xBA1, "usb_lan_function_internal_state", 0x8345434, 4, 0x27F15B0, 0x2940658),
            (0xBA2, "usb_tethering_function_internal_state", 0x8345448, 4, 0x27F1650, 0x2940680),
            (0x1384, "is_usb_lan_function_stopping", 0x876193A, 1, 0x27F160C, 0x294EBD0),
            (0x1385, "is_usb_tethering_function_stopping", 0x8761940, 1, 0x27F16AC, 0x294EBF8),
        ]
        for key, name, cell, width, site, getter in fields:
            with self.subTest(name=name):
                self.assertEqual(self.one("SELECT name,cell_va,width FROM model_settings WHERE obj=? AND id=?",
                                          self.app, key), (name, cell, width))
                self.assertEqual(self.target(self.app, site), getter)
        self.assertEqual(self.target(self.app, 0x2650728), 0x2931E80)
        self.assertEqual(self.target(self.app, 0x2650730), 0x294EB30)

    def test_bus_power_gates(self):
        self.assertEqual(self.one("SELECT target_off FROM virtual_methods WHERE obj=? AND class_name=? AND idx=2",
                                  self.app, "model::sequence_start_bus_power"), (0x2DA1ADC,))
        self.assertEqual(self.target(self.app, 0x2DA1B48), 0x2931E80)
        self.assertEqual(self.one("SELECT text FROM string_evidence WHERE obj=? AND site_off=?",
                                  self.app, 0x2DA1B5C), ("sequence_start_bus_power::run() USB_HOST_RUNNING",))
        self.assertEqual(self.target(self.app, 0x2DA1BB4), 0x2DD3B64)
        self.assertEqual(self.target(self.app, 0x2DD3B8C), 0x2E0B708)

    def test_vbus_notification_path(self):
        kernel, = self.one("SELECT obj FROM objects WHERE path='system/vmlinux.bin'")
        for name, entry in (("usb_otgcore_set_vbus", 0x2E4948), ("usb_otg_set_vbus", 0x2D2678)):
            self.assertEqual(self.one("SELECT off FROM kernel_symbols WHERE obj=? AND name=?", kernel, name),
                             (entry,))
        for site in (0x2E49A4, 0x2E49FC):
            self.assertEqual(self.target(kernel, site), 0x2D2678)
        rows = self.db.execute("SELECT site FROM symbol_references WHERE path=? AND name=? ORDER BY site",
                               ("usr/kmod/usb_portMonitor.ko", "usb_otgcore_set_vbus"))
        self.assertEqual(list(rows), [(0x2848,), (0x29AC,)])
