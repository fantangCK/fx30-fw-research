"""Windows USB driver management. Query PnP only, never open a camera handle."""

import ctypes as C
import hashlib
import os
import re
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

IDS = {"0E0E": "MSC", "0336": "Service"}
USB_DRIVERS = {"libusbk", "libusb0", "winusb"}
OEM = re.compile(r"oem[0-9]+\.inf", re.IGNORECASE)
HARDWARE = re.compile(r"USB\\VID_054C&PID_(0E0E|0336)", re.IGNORECASE)


def msg(zh, en):
    return en if os.getenv("FX30_LANG") == "en" else zh


@dataclass(frozen=True)
class Device:
    instance: str
    service: str
    inf: str
    present: bool
    problem: int = 0

    @property
    def pid(self):
        hit = HARDWARE.fullmatch(self.instance.rsplit("\\", 1)[0])
        return hit[1].upper() if hit else None

    @property
    def ready(self):
        return self.present and not self.problem and self.service.lower() in USB_DRIVERS

    def describe(self):
        state = "online" if self.present else "offline"
        return f"054C:{self.pid} {IDS[self.pid]} | {state} | {self.service or '-'} | {self.inf or '-'} | PnP {self.problem}"


def devices():
    if sys.platform != "win32":
        raise RuntimeError(msg("仅支持 Windows。", "Windows only."))
    import winreg as reg

    cm = C.WinDLL("cfgmgr32.dll")

    def value(key, name):
        try:
            return reg.QueryValueEx(key, name)[0]
        except FileNotFoundError:
            return ""

    def keys(key):
        return [reg.EnumKey(key, i) for i in range(reg.QueryInfoKey(key)[0])]

    rows = []
    root = "SYSTEM\\CurrentControlSet\\"
    with reg.OpenKey(reg.HKEY_LOCAL_MACHINE, root + r"Enum\USB") as usb:
        for hw in keys(usb):
            if not HARDWARE.fullmatch("USB\\" + hw):
                continue
            with reg.OpenKey(usb, hw) as bus:
                for serial in keys(bus):
                    instance = "USB\\" + hw + "\\" + serial
                    with reg.OpenKey(bus, serial) as dev:
                        driver = value(dev, "Driver")
                        service = value(dev, "Service")
                    inf = ""
                    if driver:
                        with reg.OpenKey(
                            reg.HKEY_LOCAL_MACHINE, root + "Control\\Class\\" + driver
                        ) as cls:
                            inf = value(cls, "InfPath").lower()
                    node, status, code = C.c_ulong(), C.c_ulong(), C.c_ulong()
                    rc = cm.CM_Locate_DevNodeW(C.byref(node), instance, 0)
                    if rc not in (0, 13):
                        raise OSError(f"CM_Locate_DevNodeW {rc}")
                    if rc == 0 and cm.CM_Get_DevNode_Status(
                        C.byref(status), C.byref(code), node, 0
                    ):
                        raise OSError("CM_Get_DevNode_Status")
                    rows.append(Device(instance, service, inf, rc == 0, code.value))
    return rows


def system_root():
    buf = C.create_unicode_buffer(32768)
    if not C.windll.kernel32.GetSystemWindowsDirectoryW(buf, len(buf)):
        raise C.WinError()
    return Path(buf.value)


def elevate(exe, args):
    """Elevate only the selected binary, wait for its real exit code."""
    from ctypes import wintypes as W

    class Info(C.Structure):
        _fields_ = [
            ("size", W.DWORD),
            ("mask", W.DWORD),
            ("hwnd", W.HWND),
            ("verb", W.LPCWSTR),
            ("file", W.LPCWSTR),
            ("args", W.LPCWSTR),
            ("cwd", W.LPCWSTR),
            ("show", C.c_int),
            ("instance", W.HINSTANCE),
            ("idlist", C.c_void_p),
            ("cls", W.LPCWSTR),
            ("key", W.HKEY),
            ("hotkey", W.DWORD),
            ("icon", W.HANDLE),
            ("process", W.HANDLE),
        ]

    info = Info(
        C.sizeof(Info),
        0x140,
        None,
        "runas",
        str(exe),
        subprocess.list2cmdline(list(map(str, args))),
        str(exe.parent),
        1,
    )
    if not C.WinDLL("shell32", use_last_error=True).ShellExecuteExW(C.byref(info)):
        raise C.WinError(C.get_last_error())
    if not info.process:
        raise RuntimeError("No process handle")
    k = C.WinDLL("kernel32", use_last_error=True)
    handle = W.HANDLE(info.process)
    try:
        code = W.DWORD()
        if k.WaitForSingleObject(handle, 0xFFFFFFFF) or not k.GetExitCodeProcess(
            handle, C.byref(code)
        ):
            raise C.WinError(C.get_last_error())
        if code.value:
            raise RuntimeError(
                f"{exe.name}: {code.value} "
                + (
                    msg("请重启后复查。", "Reboot and recheck.")
                    if code.value == 3010
                    else ""
                )
            )
    finally:
        k.CloseHandle(handle)


def pnputil(*args):
    directory = (
        "Sysnative"
        if os.getenv("PROCESSOR_ARCHITEW6432") and C.sizeof(C.c_void_p) == 4
        else "System32"
    )
    elevate(system_root() / directory / "pnputil.exe", args)


def checked_inf(path, pid):
    """Require a single hardware ID across every manufacturer and model section."""
    raw = path.read_bytes()
    text = raw.decode(
        "utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig",
        errors="replace",
    )
    sections = {}
    section = ""
    for line in text.lower().splitlines():
        line = line.partition(";")[0].strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1].strip()
        else:
            sections.setdefault(section, []).append(line)

    def fields(line):
        lhs, sep, rhs = line.partition("=")
        if not sep or not lhs.strip() or line.endswith("\\"):
            raise ValueError("Unsupported INF")
        return [s.strip().strip('"') for s in rhs.split(",")]

    def resolve_id(value):
        # Zadig stores the VID/PID in [Strings]. Reject ambiguous definitions.
        if value != r"usb\%deviceid%":
            return value
        definitions = [
            (name, line) for name, lines in sections.items()
            if name == "strings" or name.startswith("strings.")
            for line in lines if line.partition("=")[0].strip().strip('"') == "deviceid"
        ]
        if len(definitions) != 1 or definitions[0][0] != "strings":
            raise ValueError("Missing or ambiguous INF DeviceID")
        values = fields(definitions[0][1])
        if len(values) != 1 or not re.fullmatch(r"vid_[0-9a-f]{4}&pid_[0-9a-f]{4}", values[0]):
            raise ValueError("Invalid INF DeviceID")
        return "usb\\" + values[0]

    ids = set()
    for line in sections.get("manufacturer", []):
        base, *decorations = fields(line)
        if decorations and base in sections:
            decorations.append("")
        for suffix in decorations or [""]:
            name = base + ("." + suffix if suffix else "")
            if not sections.get(name):
                raise ValueError(f"Missing INF models [{name}]")
            for entry in sections[name]:
                _, *hardware = fields(entry)
                if not hardware:
                    raise ValueError("No explicit hardware ID")
                ids.update(resolve_id(item) for item in hardware)
    expected = "usb\\vid_054c&pid_" + pid.lower()
    if (
        pid not in IDS
        or ids != {expected}
        or not any(x in text.lower() for x in USB_DRIVERS)
    ):
        raise ValueError(
            msg(
                "驱动包非该相机专用，已停止。",
                "Driver package is not dedicated to this USB ID.",
            )
        )
    return hashlib.sha256(raw).hexdigest()


def select(rows, action, pid=None):
    live = [d for d in rows if d.present]
    if len(live) > 1:
        raise RuntimeError(
            msg(
                "检测到多个 Sony 接口，请仅连接一台相机。",
                "Multiple Sony interfaces. Connect one camera.",
            )
        )
    if action == "install":
        if not live or (pid and live[0].pid != pid):
            raise RuntimeError(
                msg("未找到指定模式的相机。", "No camera in requested mode.")
            )
        dev = live[0]
        if dev.ready:
            return None
        if dev.service.lower() not in ("", "usbstor") or dev.inf not in (
            "",
            "usbstor.inf",
        ):
            raise RuntimeError(
                msg(
                    "当前驱动异常或不受支持，已停止。",
                    "Unexpected current driver. Stopped.",
                )
            )
    elif action == "restore":
        eligible = [
            d
            for d in rows
            if d.service.lower() in USB_DRIVERS
            and OEM.fullmatch(d.inf)
            and (not pid or d.pid == pid)
        ]
        if not eligible:
            return None
        if len(eligible) != 1:
            raise RuntimeError(
                msg("请用 --pid 指定单一驱动。", "Select one driver with --pid.")
            )
        dev = eligible[0]
        if any(d != dev and d.inf == dev.inf for d in rows):
            raise RuntimeError(msg("驱动被共享，已停止。", "Shared driver. Stopped."))
    else:
        raise ValueError(action)
    if dev.pid not in IDS or sum(d.pid == dev.pid for d in rows) != 1:
        raise RuntimeError(
            msg("此 USB ID 有多个设备记录，无法安全区分。", "Ambiguous USB ID.")
        )
    return dev


def cache(pid):
    return Path(os.environ["LOCALAPPDATA"]) / "FX30" / "drivers" / pid


def saved(pid):
    folder = cache(pid)
    index = folder / "latest.txt"
    if not index.exists():
        return None
    digest = index.read_text(encoding="ascii").strip()
    if not re.fullmatch("[0-9a-f]{64}", digest):
        raise ValueError("Invalid driver backup")
    paths = list((folder / digest).rglob("*.inf"))
    if len(paths) != 1 or checked_inf(paths[0], pid) != digest:
        raise ValueError("Driver backup mismatch")
    return paths[0]


def backup(dev):
    digest = checked_inf(system_root() / "INF" / dev.inf, dev.pid)
    folder = cache(dev.pid)
    dest = folder / digest
    if not dest.exists():
        folder.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=folder) as temp:
            out = Path(temp) / "export"
            out.mkdir()
            pnputil("/export-driver", dev.inf, out)
            paths = list(out.rglob("*.inf"))
            if len(paths) != 1 or checked_inf(paths[0], dev.pid) != digest:
                raise RuntimeError("Driver export verification failed")
            out.rename(dest)
    (folder / "latest.txt").write_text(digest, encoding="ascii")
    print(msg("已核对备份", "Verified backup"), saved(dev.pid))
    return digest


def change(action, pid=None):
    dev = select(devices(), action, pid)
    if not dev:
        print(msg("无需更改驱动。", "No change required."))
        return False
    print(dev.describe())
    source = None
    if action == "install":
        source = saved(dev.pid)
        if not source:
            exe = Path(
                os.getenv("FX30_WDI_SIMPLE")
                or Path(__file__).with_name("wdi-simple.exe")
            ).resolve()
            if exe.name.lower() != "wdi-simple.exe" or not exe.is_file():
                raise RuntimeError(
                    msg(
                        "无驱动备份。首次请用主菜单 1 的 Zadig 安装 libusbK，或提供可信的 tools/wdi-simple.exe。",
                        "No backup. Use Zadig (menu 1) once or provide a trusted tools/wdi-simple.exe.",
                    )
                )
            exe_hash = hashlib.sha256(exe.read_bytes()).hexdigest()
            print(exe, exe_hash)
        else:
            print(source)
    print(
        msg(
            "请确认这是 FX30，已关闭素材和文件传输。驱动更改作用于同一硬件 ID，可能中断存储访问。",
            "Confirm FX30 and close files and transfers. This affects the hardware ID and may interrupt storage.",
        )
    )
    token = action.upper() + " " + dev.pid
    if input(msg("确认请输入 ", "Type ") + token + " > ").strip().upper() != token:
        raise RuntimeError(msg("已取消。", "Cancelled."))
    if dev != select(devices(), action, dev.pid):
        raise RuntimeError("USB state changed")
    if action == "restore":
        digest = backup(dev)
        if (
            dev != select(devices(), action, dev.pid)
            or checked_inf(system_root() / "INF" / dev.inf, dev.pid) != digest
        ):
            raise RuntimeError("USB state changed")
        pnputil("/delete-driver", dev.inf, "/uninstall")
    elif source:
        if saved(dev.pid) != source:
            raise RuntimeError("Driver backup changed")
        pnputil("/add-driver", source, "/install")
    else:
        if hashlib.sha256(exe.read_bytes()).hexdigest() != exe_hash:
            raise RuntimeError("Installer changed")
        with tempfile.TemporaryDirectory(prefix="fx30-wdi-") as temp:
            elevate(
                exe,
                [
                    "--vid",
                    "0x054C",
                    "--pid",
                    "0x" + dev.pid,
                    "--type",
                    "2",
                    "--name",
                    "Sony FX30 " + IDS[dev.pid],
                    "--dest",
                    temp,
                    "--inf",
                    "fx30_" + dev.pid + ".inf",
                ],
            )
    for _ in range(12):
        time.sleep(0.5)
        after = devices()
        same = [d for d in after if d.instance == dev.instance]
        if action == "install":
            ok = len(same) == 1 and same[0].ready
        else:
            removed = not (system_root() / "INF" / dev.inf).exists() and all(
                d.inf != dev.inf for d in after
            )
            ok = removed and (
                not dev.present
                or (
                    same
                    and same[0].present
                    and (
                        (
                            dev.pid == "0E0E"
                            and same[0].service.lower() == "usbstor"
                            and not same[0].problem
                        )
                        or (dev.pid == "0336" and not same[0].service)
                    )
                )
            )
        if ok:
            print(msg("驱动操作已核对", "Driver operation verified"), dev.pid)
            return True
    raise RuntimeError(
        msg(
            "无法确认驱动状态。请重新插拔后查看状态。",
            "Driver state unconfirmed. Reconnect and check status.",
        )
    )


def status():
    rows = devices()
    for pid, mode in IDS.items():
        matches = [d for d in rows if d.pid == pid]
        if not matches:
            print(f"054C:{pid} {mode} | -")
        for d in matches:
            print(d.describe())
    return rows


def menu():
    while True:
        try:
            print(msg("\nWindows USB 驱动管理", "\nWindows USB drivers"))
            status()
            print(
                msg(
                    "1 安装当前模式    2 恢复海量存储    3 卸载服务驱动    0 返回",
                    "1 Install current mode    2 Restore MSC    3 Remove service driver    0 Back",
                )
            )
            choice = input("> ").strip()
            if choice == "0":
                return
            if choice in ("1", "2", "3"):
                change(
                    "install" if choice == "1" else "restore",
                    {"2": "0E0E", "3": "0336"}.get(choice),
                )
        except (ValueError, RuntimeError, OSError) as exc:
            print("[FAIL]", exc)
            if sys.platform != "win32":
                return
        input(msg("回车继续", "Press Enter"))


def connect(open_camera, session, stop_type, capture=None):
    """Offer a driver fix before opening, then once on the known MSC -> service transition.

    capture: an optional text stream. When given, the camera-opening calls have
    their stdout redirected there (the kit's verbose USB enumeration tables);
    the interactive driver-install prompts always stay on the console."""
    import contextlib

    def open_quietly():
        if capture is None:
            return open_camera(session)
        with contextlib.redirect_stdout(capture):
            return open_camera(session)

    if not sys.stdin or not sys.stdin.isatty():
        return open_quietly()
    live = [d for d in devices() if d.present]
    if len(live) > 1:
        raise stop_type(msg("请仅连接一台相机。", "Connect only one camera."))
    try:
        if live and not live[0].ready:
            change("install", live[0].pid)
        try:
            return open_quietly()
        except stop_type as exc:
            if not str(exc).startswith(
                "EXPECTED on a first run: the camera is in service mode (054C:0336)"
            ):
                raise
            if not live or live[0].pid != "0E0E":
                raise
            if not change("install", "0336"):
                raise
        # Only connection setup was attempted. Never repeat the service body.
        return open_quietly()
    except (OSError, RuntimeError, ValueError, EOFError) as exc:
        raise stop_type(str(exc)) from exc
