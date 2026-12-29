"""Offline regression. No elevated operations or USB connections."""

import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

import fx30_driver as drv

STOCK = drv.Device(r"USB\VID_054C&PID_0E0E\ABC", "USBSTOR", "usbstor.inf", True)
K = drv.Device(STOCK.instance, "libusbK", "oem23.inf", True)
SERVICE = drv.Device(r"USB\VID_054C&PID_0336\ABC", "", "", True, 28)
INF = r"""[Version]
Class=libusbK
[Manufacturer]
%M%=FX,NTamd64
[FX.NTamd64]
%D%=Install,USB\VID_054C&PID_0E0E
"""


class Stop(Exception):
    pass


class DriverTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.inf = self.root / "INF" / K.inf
        self.inf.parent.mkdir()
        self.inf.write_text(INF, encoding="utf-16")
        self.rows = [K]

        def mock(*a, **kw):
            ctx = patch(*a, **kw)
            self.addCleanup(ctx.stop)
            return ctx.start()

        env = patch.dict(
            os.environ,
            LOCALAPPDATA=tmp.name,
            FX30_WDI_SIMPLE=str(self.root / "wdi-simple.exe"),
        )
        env.start()
        self.addCleanup(env.stop)
        self.cmd = mock("fx30_driver.elevate")
        mock("fx30_driver.devices", side_effect=lambda: self.rows)
        mock("fx30_driver.system_root", return_value=self.root)
        mock("fx30_driver.time.sleep")
        self.confirm = mock("builtins.input", return_value="RESTORE 0E0E")

    def test_restore_then_install(self):
        def run(exe, args):
            self.assertEqual(exe.name, "pnputil.exe")
            self.assertNotIn("/force", args)
            if args[0] == "/export-driver":
                (args[2] / "camera.inf").write_bytes(self.inf.read_bytes())
            elif args[0] == "/delete-driver":
                self.assertEqual(args[1:], (K.inf, "/uninstall"))
                self.inf.unlink()
                self.rows = [STOCK]
            else:
                self.assertEqual(args[0], "/add-driver")
                self.inf.write_bytes(args[1].read_bytes())
                self.rows = [K]

        self.cmd.side_effect = run
        self.assertTrue(drv.change("restore", "0E0E"))
        self.confirm.return_value = "INSTALL 0E0E"
        self.assertTrue(drv.change("install"))
        self.assertEqual(self.cmd.call_count, 3)

    def test_export_failure(self):
        with self.assertRaises(RuntimeError):
            drv.change("restore")
        self.assertEqual(self.cmd.call_count, 1)
        self.assertTrue(self.inf.exists())

    def test_foreign_and_shared(self):
        for bad in [
            INF.replace("054C", "1234"),
            INF + "%other%=Install,USB\\VID_1234&PID_ABCD\n",
            INF.replace("0E0E", "0E0E&MI_00"),
        ]:
            self.inf.write_text(bad)
            with self.assertRaises(ValueError):
                drv.change("restore")
        self.cmd.assert_not_called()

    def test_cancel(self):
        self.confirm.return_value = "n"
        with self.assertRaises(RuntimeError):
            drv.change("restore")
        self.cmd.assert_not_called()

    def test_ambiguity(self):
        with self.assertRaises(RuntimeError):
            drv.select([STOCK, SERVICE], "install")
        with self.assertRaises(RuntimeError):
            drv.select(
                [K, drv.Device(K.instance + "2", K.service, K.inf, False)], "restore"
            )
        self.assertIsNone(drv.select([STOCK], "restore"))
        self.assertIsNone(drv.select([K], "install"))

    def test_transition(self):
        opener = Mock(
            side_effect=[
                Stop(
                    "EXPECTED on a first run: the camera is in service mode (054C:0336)"
                ),
                "ok",
            ]
        )
        with (
            patch.object(sys.stdin, "isatty", return_value=True),
            patch.object(drv, "change", return_value=True) as change,
        ):
            self.assertEqual(drv.connect(opener, None, Stop), "ok")
            change.assert_called_once_with("install", "0336")
            self.assertEqual(opener.call_count, 2)
            opener = Mock(side_effect=Stop("unrelated"))
            with self.assertRaises(Stop):
                drv.connect(opener, None, Stop)
            self.assertEqual(opener.call_count, 1)

    def test_wdi(self):
        self.rows = [SERVICE]
        self.confirm.return_value = "INSTALL 0336"
        with self.assertRaises(RuntimeError):
            drv.change("install")
        self.cmd.assert_not_called()
        (self.root / "wdi-simple.exe").write_bytes(b"fixture")

        def run(exe, args):
            self.assertEqual(
                args[:6], ["--vid", "0x054C", "--pid", "0x0336", "--type", "2"]
            )
            self.rows = [drv.Device(SERVICE.instance, "libusbK", "oem99.inf", True)]

        self.cmd.side_effect = run
        self.assertTrue(drv.change("install"))


if __name__ == "__main__":
    unittest.main()
