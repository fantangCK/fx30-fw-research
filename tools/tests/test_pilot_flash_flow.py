"""Offline regression for the upstream-aligned Pilot flash workflow wrapper."""

import json
import sys
import tempfile
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "pilot"))

import fx30_driver
import pilot_flash as pf

import fx30


class MenuWorkflowTests(unittest.TestCase):
    def test_plan_runs_keep_upstream_output_absent_and_resolve_after_selection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / 'local'
            work = root / 'device/flash'
            with (patch.object(pf.paths, 'LOCAL_ROOT', root), patch.object(pf, 'WORK', work),
                  patch.object(pf, 'ACTIVE_PLAN', work / 'active-plan.json')):
                first, second = pf.new_plan_dir(), pf.new_plan_dir()
                self.assertNotEqual(first.name, second.name)
                self.assertFalse(first.exists())
                self.assertFalse(second.exists())
                first.mkdir()
                for name in ('patch.json', 'pilot.so', 'pilot_ap_flash.so'):
                    (first / name).touch()
                pf.set_active_plan(first)
                self.assertEqual(pf.active_plan(), first.resolve())
                with self.assertRaises(ValueError):
                    pf.set_active_plan(root / 'outside')
                self.assertEqual(pf.active_plan(), first.resolve())

    def test_menu_exposes_upstream_phases_and_local_checks(self):
        steps = fx30.PILOT_FLASH_STEPS
        self.assertEqual({k for k,v in steps.items() if v['write']}, pf.WRITE_ACTIONS - {'ap-purge'})
        self.assertEqual({k for k,v in steps.items() if v['camera']}, pf.CAMERA_ACTIONS - {'ap-purge'})
        for name in ('doctor', 'plan', 'snapshot-check', 'map-check', 'dso-check', 'dso-build', 'dso-use-local'):
            self.assertFalse(steps[name]['camera'])
        self.assertIn('≥5 秒', steps['ap-install']['notice'])
        self.assertIn('拔电池 ≥10 秒', steps['cp-install']['notice'])
        for field in ('RESULT=OK', 'cp_magic=0x4d44', 'cp_ro=0', 'wbi_status=clear'):
            self.assertIn(field, steps['cp-writer-check']['notice'])

    def test_snapshot_missing_is_read_only_and_checks_every_component(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / 'local'
            with (patch.object(pf.paths, 'LOCAL_ROOT', root), patch('builtins.print') as output,
                  patch.object(pf, 'run_camera_action') as camera):
                self.assertEqual(pf.cmd_snapshot_check(), 1)
                camera.assert_not_called()
                self.assertFalse(root.exists())
                for label in ('AP', 'CP', 'SDB'):
                    self.assertTrue(any(str(c.args[0]).startswith('[FAIL] ' + label + ':')
                                        for c in output.call_args_list))

    def test_wizard_requires_machine_checked_states_and_stops_before_cp(self):
        calls = []
        def run(args):
            calls.append(args)
            return int(args == ['ap-check', '--expect', 'patched'])
        with patch('builtins.input', side_effect=['6.01', '1']), patch.object(fx30, 'confirm_execution', return_value=True), \
             patch.object(fx30, 'pilot_checkpoint', return_value=True), patch.object(fx30.core, 'run_pilot_flash', run):
            fx30.pilot_install_wizard()
        self.assertEqual(calls, [['dso-check'], ['doctor'], ['ap-prepare', '--expect', 'baseline'],
                                 ['ap-writer-check', '--expect', 'baseline'], ['ap-check', '--expect', 'baseline'],
                                 ['ap-install', '--yes'], ['ap-check', '--expect', 'patched']])


    def test_wizard_requires_both_cp_readbacks(self):
        with (patch('builtins.input', side_effect=['6.01', '2']),
              patch.object(fx30, 'confirm_execution', return_value=True),
              patch.object(fx30, 'pilot_checkpoint', return_value=True),
              patch.object(fx30.core, 'run_pilot_flash', return_value=0) as run):
            fx30.pilot_install_wizard()
        commands = [c.args[0] for c in run.call_args_list]
        self.assertEqual(commands[:3], [['dso-build'], ['dso-check'], ['doctor']])
        self.assertEqual(commands[-4:], [['cp-check', '--expect', 'baseline'],
                                         ['cp-writer-check', '--expect', 'baseline'],
                                         ['cp-install', '--yes'], ['cp-check', '--expect', 'patched']])

    def test_cancel_never_dispatches_a_write(self):
        with (patch.object(fx30, 'confirm_execution', return_value=False),
              patch.object(fx30.core, 'run_pilot_flash') as run):
            for sub in fx30.PILOT_FLASH_STEPS:
                self.assertFalse(fx30.run_pilot_step(sub))
            run.assert_not_called()


class ArtifactTests(unittest.TestCase):
    def test_prepare_preserves_existing_plan_and_binds_installed_readback(self):
        with (tempfile.TemporaryDirectory() as tmp, patch.object(pf, 'WORK', Path(tmp)),
              patch.object(pf, 'LAST_PREPARE_STATE', Path(tmp) / 'last.json'),
              patch.object(pf, 'ACTIVE_PLAN', Path(tmp) / 'active.json'),
              patch.object(pf, 'invalidate_cp_preflight'), patch.object(pf, 'require_usb_deps'),
              patch.object(pf, 'precheck'), patch.object(pf, 'completed_map'),
              patch.object(pf, 'new_plan_dir', return_value=Path(tmp) / 'new'),
              patch.object(pf, 'run_logged', return_value=0) as run):
            previous = Path(tmp) / 'previous'
            previous.mkdir()
            for name in ('patch.json', 'pilot.so', 'pilot_ap_flash.so'):
                (previous / name).touch()
            pf.set_active_plan(previous)
            run.last_log_path = Path(tmp) / 'prepare.log'
            run.last_log_path.write_text('AP patch windows already match the target; no preparation files created.\n'
                                         f'before sha256={pf.APPFW_PILOT_PATCHED_SHA256}\n')
            self.assertEqual(pf.run_camera_action('ap-prepare'), 0)
            command = run.call_args.args[0]
            self.assertEqual(command[command.index('--writer') + 1], str(pf.WRITER))
            self.assertEqual(pf.last_prepare_state()['plan_dir'], previous.name)
            self.assertEqual(pf.last_prepare_state()['state'], 'already-installed-clean')
            pf.new_plan_dir().mkdir()
            (pf.new_plan_dir() / 'patch.json').touch()
            with patch.object(pf, 'assess_plan_image', return_value={'pilot_state': 'mixed'}), \
                 self.assertRaises(RuntimeError):
                pf.run_camera_action('ap-prepare')
            self.assertEqual(pf.active_plan(), previous.resolve())
            self.assertEqual(pf.last_prepare_state()['state'], 'incomplete')

    def test_update_requires_recent_patched_readback_for_this_plan(self):
        plan = Path('ap-plan-a')
        now = datetime.now(timezone.utc)
        valid = {"state": 'already-installed-clean', "plan_dir": plan.name,
                 "before_sha256": pf.APPFW_PILOT_PATCHED_SHA256, "utc": now.isoformat()}
        with (patch.object(pf, 'last_prepare_state') as latest,
              patch.object(pf, 'assess_plan_image', return_value={'pilot_state': 'stock', 'nonwindow_stock': True}),
              patch.object(pf, 'verify_install_plan') as verify):
            for change in ({"plan_dir": 'ap-plan-b'}, {"state": 'plan-generated'},
                           {"before_sha256": pf.APPFW_BASELINE_SHA256},
                           {"utc": (now - timedelta(minutes=31)).isoformat()},
                           {"utc": (now + timedelta(minutes=1)).isoformat()}):
                latest.return_value = {**valid, **change}
                with self.subTest(change=change), self.assertRaises(RuntimeError):
                    pf.guard_against_unverified_firmware('ap-update-pilot', plan)
            verify.assert_not_called()
            latest.return_value = valid
            pf.guard_against_unverified_firmware('ap-update-pilot', plan)
            verify.assert_called_once_with(plan, prior_to_update=True)

    def test_update_and_restore_consume_readback_even_on_failure(self):
        with (tempfile.TemporaryDirectory() as tmp, patch.object(pf, 'WORK', Path(tmp)),
              patch.object(pf, 'LAST_PREPARE_STATE', Path(tmp) / 'last.json'),
              patch.object(pf, 'active_plan', return_value=Path(tmp)),
              patch.object(pf, 'invalidate_cp_preflight'), patch.object(pf, 'require_usb_deps'),
              patch.object(pf, 'precheck'), patch.object(pf, 'completed_map'),
              patch.object(pf, 'require_ap_writer'), patch.object(pf, 'guard_against_unverified_firmware'),
              patch.object(pf, 'upstream_update_plan', return_value=Path(tmp)),
              patch.object(pf, 'run_logged', return_value=4) as run):
            with self.assertRaises(RuntimeError):
                pf.run_camera_action('ap-update-pilot')
            run.assert_not_called()
            for action in ('ap-update-pilot', 'ap-restore', 'ap-full-uninstall'):
                pf.record_last_prepare_state('already-installed-clean', plan_dir=Path(tmp).name)
                self.assertEqual(pf.run_camera_action(action, yes=True), 4)
                self.assertNotEqual(pf.last_prepare_state()['state'], 'already-installed-clean')

    def test_upstream_plan_rejects_modified_dso_writer_and_patch(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(pf, 'DSO_SHA256', pf.sha256(b'dso')), \
             patch.object(pf, 'AP_WRITER_SHA256', pf.sha256(b'writer')):
            folder = Path(tmp)
            source = pf.completed_map(write=False)
            plan = {'schema': source['schema'], 'runtime': source['runtime'],
                    'target': {k:v for k,v in source['target'].items() if k != 'coordinate_rule'},
                    'patches': [{k: row[k] for k in ('id', 'file_offset', 'length', 'original_bytes', 'target_bytes')}
                                for row in source['patches']]}
            for name, field, data in [('pilot.so', 'pilot_dso', b'dso'), ('pilot_ap_flash.so', 'flash_writer', b'writer')]:
                (folder / name).write_bytes(data)
                plan[field] = {'size_bytes': len(data), 'sha256': pf.sha256(data)}
            (folder / 'patch.json').write_text(json.dumps(plan))
            pf.verify_install_plan(folder)
            for name in ('pilot.so', 'pilot_ap_flash.so'):
                original = (folder / name).read_bytes()
                (folder / name).write_bytes(b'foreign')
                with self.assertRaises(RuntimeError):
                    pf.verify_install_plan(folder)
                (folder / name).write_bytes(original)
            plan['patches'][0]['target_bytes'] = '00'
            (folder / 'patch.json').write_text(json.dumps(plan))
            with self.assertRaises(RuntimeError):
                pf.verify_install_plan(folder)
            pf.guard_against_unverified_firmware('ap-restore', folder)

    def test_dso_rejects_invalid_and_unpinned_custom_file(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(pf, 'WORK', Path(tmp)), \
             patch.object(pf, 'DSO_DEST', Path(tmp) / 'pilot_fx30.so'):
            pf.DSO_DEST.write_bytes(b'bad')
            self.assertNotEqual(pf.cmd_dso_check(), 0)
            other = Path(tmp) / 'custom.so'
            other.write_bytes(b'not pinned')
            with patch.object(pf, 'validate_dso'):
                self.assertNotEqual(pf.cmd_dso_check(), 0)
                with self.assertRaisesRegex(RuntimeError, 'SHA-256'):
                    pf.cmd_dso_use_local(other)
            self.assertEqual(pf.DSO_DEST.read_bytes(), b'bad')

    def test_ap_readback_requires_matching_state_and_resident_dso(self):
        text = (f'appFw.so: 79032104 bytes sha256={pf.APPFW_PILOT_PATCHED_SHA256}\nstate: patched profile=stock\n'
                f'persistent bootstrap: {pf.DSO_BYTES} bytes sha256={pf.DSO_SHA256}\n')
        pf.verify_ap_check(text, 'patched')
        for bad in (text.replace(pf.DSO_SHA256, '0'*64), text.replace('patched', 'baseline'),
                    text.replace(pf.APPFW_PILOT_PATCHED_SHA256, '0'*64), text + text):
            with self.assertRaises(RuntimeError):
                pf.verify_ap_check(bad, 'patched')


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
        self.target = pf.completed_map(write=False)["cp"]["patch"]["target"]
        self.now = datetime.now(timezone.utc)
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
            "utc": (self.now - timedelta(minutes=2)).isoformat(),
            "state": "baseline", "window_mask": "0x0", "clean": True, "size": self.target["size_bytes"],
            "sha256": self.target["sha256"],
        }

    def good_writer(self, utc=None):
        return {
            "utc": utc or self.now.isoformat(),
            "fields": {
                "RESULT": "OK", "state": "baseline", "window_mask": "0x0", "mode": "check",
                "cp_size": str(self.target["size_bytes"]), "cp_statfs_rc": "0",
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
        self.write_state(self.good_check(), self.good_writer((self.now - timedelta(minutes=3)).isoformat()))
        with self.assertRaisesRegex(RuntimeError, "cp-check → 重新上电 → cp-writer-check"):
            pf.guard_cp_install_sequence()

    def test_stale_check_or_wrong_mask_refuses(self):
        for override in ({'utc': (self.now-timedelta(days=1)).isoformat()}, {'window_mask': '0x1'}, {'size': 1}):
            self.write_state({**self.good_check(), **override}, self.good_writer())
            with self.assertRaises(RuntimeError):
                pf.guard_cp_install_sequence()

    def test_failed_rechecks_and_writes_invalidate_old_evidence(self):
        for action in ('cp-check', 'cp-writer-check', 'cp-install'):
            self.write_state(self.good_check(), self.good_writer())
            with patch.object(pf, 'require_usb_deps'), patch.object(pf, 'precheck'), \
                 patch.object(pf, 'completed_map'), patch.object(pf, 'guard_cp_install_sequence'), \
                 patch.object(pf, 'run_logged', return_value=4):
                self.assertEqual(pf.run_camera_action(action, yes=True), 4)
            self.assertNotIn('writer-check', pf.load_cp_preflight())

    def test_cp_final_hash_mask_and_no_leftovers(self):
        check = dict(self.good_check(), state='patched', window_mask='0x3', sha256=self.target['patched_sha256'])
        pf.verify_cp_check(check, 'patched')
        for field, wrong in [('state', 'baseline'), ('sha256', self.target['sha256']), ('window_mask', '0x1'), ('clean', False)]:
            with self.assertRaises(RuntimeError):
                pf.verify_cp_check({**check, field: wrong}, 'patched')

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
