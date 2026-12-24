#!/usr/bin/env python3
"""Structured bilingual console display for camera service sessions.

The camera-test kit under reference/ prints verbose English diagnostic lines
(USB enumeration tables, long parentheticals, full SHA-256 hex). This module
renders the same events as a compact step-by-step display: Chinese by default,
English when FX30_LANG=en.

Nothing is hidden or lost:
  - every original line is written to console-raw.log inside the session folder
  - the structured transcript (transcript.jsonl) and manifest are unchanged
  - lines this module does not recognise are printed as-is, indented

No file under reference/ is modified. The session object is created by our own
tools; shadowing its say/finish attributes is plain composition on our object.
"""

import contextlib
import os
import re
import sys


def english():
    return os.environ.get("FX30_LANG") == "en"


def pick(zh, en):
    return en if english() else zh


def fmt_bytes(n):
    return f"{n:,}"


class Display:
    """Curated progress lines, written to the real stdout (never captured)."""

    def __init__(self, stream=None):
        self.stream = stream if stream is not None else sys.stdout

    def emit(self, text=""):
        print(text, file=self.stream, flush=True)

    def step(self, number, total, zh, en):
        self.emit(pick(f"\n[{number}/{total}] {zh}", f"\n[{number}/{total}] {en}"))

    def ok(self, zh, en):
        self.emit(pick(f"  [OK] {zh}", f"  [OK] {en}"))

    def info(self, zh, en):
        self.emit(pick(f"  {zh}", f"  {en}"))

    def warn(self, zh, en):
        self.emit(pick(f"  [警告] {zh}", f"  [WARN] {en}"))

    def fail(self, zh, en):
        self.emit(pick(f"\n[失败] {zh}", f"\n[FAIL] {en}"))

    def raw(self, text):
        """A line this display does not recognise: shown as-is, indented."""
        self.emit("  " + text)

    def banner(self, zh, en):
        line = "=" * 56
        self.emit(line)
        self.emit(pick(zh, en))
        self.emit(line)


# --------------------------------------------------------------------------
# session.say rendering: map the kit's English lines to compact bilingual ones.
# Each rule: (regex, handler) where handler(match) -> (zh, en).
# A handler returning None suppresses a purely redundant line.
# --------------------------------------------------------------------------

def _mass_storage(match):
    return (
        f"检测到相机：{match[1]}（MSC 海量存储模式 {match[2]}）",
        f"camera detected: {match[1]} (mass-storage mode {match[2]})",
    )


def _first_exchange(match):
    return (
        f"首轮交换按预期提前结束（{match[1]}），转为等待服务设备",
        f"first exchange ended early as expected ({match[1]}); looking for the service device",
    )


def _leftover(match):
    return (
        f"复用已校验的残留分块 {match[1]}（内容一致，跳过重写）",
        f"reusing verified leftover {match[1]} (identical contents)",
    )


def _sending_part(match):
    return (
        f"发送 {match[1]}（{fmt_bytes(int(match[2]))} 字节）…",
        f"sending {match[1]} ({fmt_bytes(int(match[2]))} bytes)…",
    )


def _verified_part(match):
    return (
        f"{match[1]}  {fmt_bytes(int(match[2]))} 字节  读回一致  sha256 {match[3]}",
        f"{match[1]}  {fmt_bytes(int(match[2]))} B  read-back identical  sha256 {match[3]}",
    )


def _sending_trigger(match):
    return (
        f"写入触发库（{fmt_bytes(int(match[1]))} 字节），等待相机装配 RAMFX（最长约 30 秒）…",
        f"writing the trigger ({fmt_bytes(int(match[1]))} bytes); the camera assembles RAMFX (up to ~30 s)…",
    )


def _trigger_status(match):
    return (
        f"触发库已接受（status {match[1]}）",
        f"trigger accepted (status {match[1]})",
    )


def _removal(match):
    return (
        f"已清理临时文件 {match[1]}",
        f"scratch file removed: {match[1]}",
    )


def _clear_saved(match):
    return (
        f"删除此前保存的{match[1]}（{fmt_bytes(int(match[2]))} 字节）",
        f"deleting the previously saved {match[1]} ({fmt_bytes(int(match[2]))} bytes)",
    )


SAY_RULES = [
    (re.compile(r"^(.+?) is a camera in mass storage mode \((\w+:\w+)\)$"), _mass_storage),
    (re.compile(r"^Switching to service mode$"),
     lambda m: ("正在请求相机切换到服务模式…", "asking the camera to switch to service mode…")),
    (re.compile(r"^First exchange ended early \((\w+)\); looking for the service device$"), _first_exchange),
    (re.compile(r"^Waiting for the camera to switch$"),
     lambda m: ("等待相机重新枚举为服务设备…", "waiting for the camera to re-enumerate…")),
    (re.compile(r"^Found a camera in service mode$"),
     lambda m: ("[OK] 服务模式设备已连接（054C:0336）", "[OK] service-mode device connected (054C:0336)")),
    (re.compile(r"^Authenticating$"), None),
    (re.compile(r"^Known-answer read: DeviceInfo\.xml equals the 6\.01 file"),
     lambda m: ("[OK] 固件身份核验通过：DeviceInfo.xml 与 ILME-FX30 6.01 一致",
      "[OK] identity check passed: DeviceInfo.xml is the ILME-FX30 6.01 file")),
    (re.compile(r"^Reusing verified leftover (ramfx-\d\d\.part)$"), _leftover),
    (re.compile(r"^Sending (ramfx-\d\d\.part) \((\d+) bytes\)$"), _sending_part),
    (re.compile(r"^Verified (ramfx-\d\d\.part) (\d+) ([0-9a-f]{64})$"), _verified_part),
    (re.compile(r"^All parts verified on the camera$"),
     lambda m: ("[OK] 全部分块已在相机上读回校验一致", "[OK] all parts verified on the camera by read-back")),
    (re.compile(r"^Sending trigger \((\d+) bytes\)$"), _sending_trigger),
    (re.compile(r"^Trigger write and load: (0x[0-9a-fA-F]+) \(ok\)$"), _trigger_status),
    (re.compile(r"^Removal confirmed (.+)$"), _removal),
    (re.compile(r"^Deleting previously saved (.+?) \((\d+) bytes\)$"), _clear_saved),
    (re.compile(r"^Stop request sent$"),
     lambda m: ("[OK] 已发送停止请求，相机退出服务模式", "[OK] stop request sent; the camera leaves service mode")),
    (re.compile(r"^USB response incomplete\. Reconnect and run remove with the same package\.$"),
     lambda m: ("[警告] USB 应答不完整。重新连接后用同一包运行 remove 清理。",
      "[WARN] USB response incomplete. Reconnect and run remove with the same package.")),
]


def render_say(text):
    """Map one original session line to (zh, en), or None for pass-through."""
    for pattern, handler in SAY_RULES:
        match = pattern.match(text)
        if match:
            if handler is None:
                return ("", "")  # redundant with the step display: drop
            return handler(match)
    return None


def make_session_say(session, display, rawlog):
    """Replacement for session.say: transcript unchanged, console curated,
    originals preserved in console-raw.log. Unknown lines pass through."""
    log = session.log

    def say(text):
        log("note", text=text)
        rawlog.write(text + "\n")
        rawlog.flush()
        rendered = render_say(text)
        if rendered is None:
            display.raw(text)
        elif rendered != ("", ""):
            zh, en = rendered
            display.emit(pick("  " + zh, "  " + en))

    return say


# --------------------------------------------------------------------------
# StopTest messages: translate the common user-facing ones, keep the rest
# verbatim (they are safety diagnostics; hiding detail would be worse).
# --------------------------------------------------------------------------

STOP_RULES = [
    (re.compile(r"^libusb sees (\d+) Sony mass-storage and (\d+) Sony service devices"),
     lambda m: (f"没有找到唯一的一台相机（libusb 看到 {m[1]} 台存储设备、{m[2]} 台服务设备）。"
                "请确认：相机 USB 连接模式为 Mass Storage、已用 Zadig 装好 libusb 驱动、拔掉其他索尼 USB 设备。",
                f"no single camera found ({m[1]} mass-storage, {m[2]} service devices visible to libusb). "
                "Check Mass Storage mode, the Zadig driver, and unplug other Sony USB devices.")),
    (re.compile(r"^the camera did not come back as a service device within 5 seconds"),
     lambda m: ("相机未在 5 秒内返回服务模式。保持相机开机、确认 USB 供电已关闭后重试。",
                "the camera did not come back as a service device within 5 seconds. "
                "Keep it powered on, check USB power supply is off, and retry.")),
    (re.compile(r"^EXPECTED on a first run: the camera is in service mode"),
     lambda m: ("服务模式设备缺少 libusb 驱动（首次使用必经步骤）。"
                "保持相机连接开机，按提示为该设备安装驱动后会自动重试。",
                "the service-mode device has no libusb driver yet (expected on a first run). "
                "Leave the camera connected; the driver install is offered automatically.")),
    (re.compile(r"^DeviceInfo\.xml is not the file of the 6\.01 update"),
     lambda m: ("固件身份核验失败：DeviceInfo.xml 不是 FX30 6.01 的文件。已安全停止，未写入任何内容。",
                "identity check failed: DeviceInfo.xml is not the FX30 6.01 file. Stopped safely; nothing was written.")),
    (re.compile(r"^/tmp/jbusy exists"),
     lambda m: ("相机忙标记 /tmp/jbusy 存在：相机当前会拒绝触发库。已安全停止。",
                "/tmp/jbusy exists; the camera would refuse the trigger. Stopped safely.")),
    (re.compile(r"^a foreign libJit\.so is already on the service partition"),
     lambda m: ("服务分区上已有一个不属于本包的 libJit.so。未覆盖任何内容，已安全停止。",
                "a foreign libJit.so is already on the service partition. Nothing was overwritten.")),
    (re.compile(r"^foreign contents at (.+?); nothing was overwritten$"),
     lambda m: (f"{m[1]} 存在外来内容。未覆盖任何内容，已安全停止。",
                f"foreign contents at {m[1]}; nothing was overwritten.")),
    (re.compile(r"^pyusb found no libusb library"),
     lambda m: ("pyusb 找不到 libusb。请先用 Zadig 给相机（MSC 模式）安装 libusb 驱动后重试。",
                "pyusb found no libusb library. Install the driver with Zadig for the camera in Mass Storage mode, then retry.")),
]


def render_stop(text):
    for pattern, handler in STOP_RULES:
        match = pattern.match(text)
        if match:
            return handler(match)
    return None


def quiet_finish(session, rawlog):
    """Shadow session.finish on our own session object: the manifest and
    transcript are written exactly as before; the two English console lines
    go to console-raw.log instead of the curated display."""
    original = session.finish

    def finish(status, error=None):
        with contextlib.redirect_stdout(rawlog):
            return original(status, error)

    session.finish = finish
