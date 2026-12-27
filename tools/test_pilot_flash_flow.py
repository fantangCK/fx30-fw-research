"""Offline regression for the upstream-aligned Pilot flash workflow wrapper."""

import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "pilot"))

import fx30
import fx30_driver
import pilot_flash as pf


class MenuWorkflowTests(unittest.TestCase):
    def test_menu_exposes_upstream_phases_and_local_checks(self):
        by_num = {item["num"]: item for item in fx30.PILOT_FLASH_ITEMS}
        self.assertEqual(len(by_num), 21)
        self.assertEqual(by_num[5]["sub"], "ap-prepare")
        self.assertEqual(by_num[6]["sub"], "ap-writer-check")
        self.assertEqual(by_num[7]["sub"], "ap-check")
        self.assertEqual(by_num[8]["sub"], "ap-install")
        self.assertEqual(by_num[14]["sub"], "cp-check")
        self.assertEqual(by_num[15]["sub"], "cp-writer-check")
        self.assertEqual(by_num[16]["sub"], "cp-install")
        self.assertEqual(by_num[19]["local"], "guide")
        self.assertEqual(by_num[20]["sub"], "map-check")
        self.assertEqual(by_num[21]["local"], "drivers")

    def test_upstream_timing_and_cp_fields_are_in_menu_text(self):
        items = {item["num"]: item for item in fx30.PILOT_FLASH_ITEMS}
        self.assertIn("≥5 秒", items[8]["notice"])
        self.assertIn("RESULT=OK", items[15]["notice"])
        self.assertIn("cp_magic=0x4d44", items[15]["notice"])
        self.assertIn("cp_ro=0", items[15]["notice"])
        self.assertIn("wbi_status=clear", items[15]["notice"])
        self.assertIn("拔电池 ≥10 秒", items[16]["notice"])
        self.assertIn("patched/0x3", items[16]["notice"])
        self.assertIn("USBSTOR", items[21]["notice"])


class DriverPrecheckTests(unittest.TestCase):
    def test_connected_normal_msc_is_error_only_for_camera_operation(self):
        normal = fx30_driver.Device(r"USB\VID_054C&PID_0E0E\ABC", "USBSTOR", "usbstor.inf", True)
        with patch.object(fx30_driver, "devices", return_value=[normal]):
            errors, warnings = pf.driver_warnings(camera_required=False)
            self.assertFalse(errors)
            self.assertTrue(any("054C:0E0E" in item and "USBSTOR" in item for item in warnings))
            errors, warnings = pf.driver_warnings(camera_required=True)
            self.assertTrue(any("054C:0E0E" in item and "USBSTOR" in item for item in errors))


class CpSequenceGuardTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.state = Path(tmp.name) / "cp-preflight.json"
        self.target = pf.completed_map()["cp"]["patch"]["target"]
        self.patch = patch.object(pf, "CP_PREFLIGHT", self.state)
        self.patch.start()
        self.addCleanup(self.patch.stop)

    def write_state(self, check=None, writer=None):
        data = {}
        if check is not None:
            data["check"] = check
        if writer is not None:
            data["writer-check"] = writer
        self.state.write_text(json.dumps(data), encoding="utf-8")

    def good_check(self):
        return {
            "utc": "2026-12-27T01:00:00+00:00",
            "state": "baseline",
            "sha256": self.target["sha256"],
        }

    def good_writer(self, utc="2026-12-27T01:10:00+00:00"):
        return {
            "utc": utc,
            "fields": {
                "RESULT": "OK",
                "cp_magic": "0x4d44",
                "cp_ro": "0",
                "wbi_status": "clear",
            },
        }

    def test_missing_check_refuses_before_launch(self):
        with self.assertRaisesRegex(RuntimeError, "cp-check"):
            pf.guard_cp_install_sequence()

    def test_good_upstream_sequence_passes(self):
        self.write_state(self.good_check(), self.good_writer())
        pf.guard_cp_install_sequence()

    def test_writer_must_follow_check(self):
        self.write_state(self.good_check(), self.good_writer("2026-12-27T00:50:00+00:00"))
        with self.assertRaisesRegex(RuntimeError, "cp-check → 重新上电 → cp-writer-check"):
            pf.guard_cp_install_sequence()

    def test_wbi_not_clear_refuses(self):
        writer = self.good_writer()
        writer["fields"]["wbi_status"] = "wbi2"
        self.write_state(self.good_check(), writer)
        with self.assertRaisesRegex(RuntimeError, "wbi_status"):
            pf.guard_cp_install_sequence()

    def test_patched_target_is_not_reinstalled(self):
        check = self.good_check()
        check.update({"state": "patched", "sha256": self.target["patched_sha256"]})
        self.write_state(check, self.good_writer())
        with self.assertRaisesRegex(RuntimeError, "不要重复 cp-install"):
            pf.guard_cp_install_sequence()

    def test_upstream_output_is_recorded_and_mutation_invalidates(self):
        log = self.state.parent / "cp.log"
        log.write_text(
            "CP image (/cp/cpapp-b.bin): 17220776 bytes sha256=" + self.target["sha256"] + "\n"
            "CP state: baseline (window_mask=0x0)\n",
            encoding="utf-8",
        )
        pf.run_logged.last_log_path = log
        pf.record_cp_success("cp-check")
        data = json.loads(self.state.read_text(encoding="utf-8"))
        self.assertEqual(data["check"]["state"], "baseline")
        self.assertEqual(data["check"]["sha256"], self.target["sha256"])

        log.write_text(
            "A6700CPFLASH\nRESULT=OK\nmode=check\nstate=baseline\n"
            "window_mask=0x0\ncp_magic=0x4d44\ncp_ro=0\nwbi_status=clear\n",
            encoding="utf-8",
        )
        pf.record_cp_success("cp-writer-check")
        data = json.loads(self.state.read_text(encoding="utf-8"))
        self.assertEqual(data["writer-check"]["fields"]["cp_magic"], "0x4d44")

        pf.record_cp_success("cp-install")
        data = json.loads(self.state.read_text(encoding="utf-8"))
        self.assertNotIn("check", data)
        self.assertNotIn("writer-check", data)
        self.assertEqual(data["last-mutation"]["action"], "cp-install")


if __name__ == "__main__":
    unittest.main()
