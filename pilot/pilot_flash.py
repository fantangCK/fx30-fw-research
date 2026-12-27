#!/usr/bin/env python3
"""FX30 Pilot framework firmware injection and restore (AP / CP / WBI).

Wraps the upstream Pilot flashing toolchain (pilot/upstream/tools/pilot.py flash)
with FX30 6.01 specifics baked in:

- completes the missing ``runtime`` block in upstream targets/fx30/patch.json
  (generated from upstream models.json — without it the flasher would fall back
  to the legacy a6700 identity and stage the DSO at the wrong path);
- acquires pilot_fx30.so from the pinned GitHub release download or the local
  developer rebuild (pilot/binaries/real/, see binaries/build-real-fx30.py);
- fixes all host-side state under pilot/local/ (device-state, backups, plan
  dirs, operation logs). Nothing writes to ramfx session directories, dumps/,
  or reference/ — pilot and ramfx tooling logs stay fully separate.

Every camera operation is a thin pass-through to the upstream flasher. Write
operations require --yes here and are only reached after the interactive
confirmation in fx30.py.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import urllib.request
from datetime import datetime, timezone
from pathlib import Path

PILOT_DIR = Path(__file__).resolve().parent
ROOT = PILOT_DIR.parent
sys.path.insert(0, str(ROOT / "tools"))

UPSTREAM = PILOT_DIR / "upstream"
PILOT_PY = UPSTREAM / "tools" / "pilot.py"
TRANSPORT = UPSTREAM / "patch"
MAP_SRC = UPSTREAM / "targets" / "fx30" / "patch.json"
WRITER = UPSTREAM / "patch" / "pilot_ap_flash.so"
INIT = "git submodule update --init --recursive pilot/upstream"

WORK = PILOT_DIR / "local" / "flash"
LOGS = PILOT_DIR / "local" / "flash-logs"
STATE = PILOT_DIR / "local" / "device-state"
MAP_OUT = WORK / "fx30-patch-runtime.json"
DSO_DEST = WORK / "pilot_fx30.so"
CP_PREFLIGHT = WORK / "cp-preflight.json"
ACTIVE_PLAN = WORK / "active-plan.json"
LAST_PREPARE_STATE = WORK / "last-ap-prepare-state.json"
LOCAL_DSO = PILOT_DIR / "binaries" / "real" / "pilot_fx30.so"

# The pinned artifact is the official FX30 pre-release framework (unpatched):
# it keeps the pilot_module_model_fx30 isolation check intact, and every module
# we deploy carries that tag legitimately, so the check passes as designed.
# The older nop-patched rebuild (sha256 bd796fb4…, build-real-fx30.py) existed
# only to accommodate the tag-less pre-release menu_ui binary and is obsolete —
# do not use it: the nop removes the cross-model loading protection.
# FX30_PILOT_DSO_URL overrides the download URL for testing/mirroring;
# the pinned hash is never overridden.
DSO_RELEASE_URL = (
    "https://github.com/giggity-flip/Pilot-fx30/releases/download/"
    "fx30-v0.1.0-pre.1/pilot_fx30.so"
)
DSO_RELEASE_SHA256 = "9785c8de0d84a4d3787835ea924079d1d80857441d6d57f688f772dfeabcc92f"
DSO_LOCAL_SHA256 = DSO_RELEASE_SHA256

FX30_MARKERS = ("pilot_fx30_v1_marker", "pilot_fx30_v1_on_mount", "pilot_fx30_get_api")
FOREIGN_MARKERS = ("pilot_a6700_v1_marker", "pilot_a7c2_v1_marker")

CAMERA_ACTIONS = {
    "ap-prepare", "ap-check", "ap-writer-check", "ap-install", "ap-restore",
    "ap-update-pilot", "ap-purge", "ap-full-uninstall", "wbi-clear", "wbi-restore",
    "cp-check", "cp-writer-check", "cp-install", "cp-restore", "cp-repair-restore",
}
WRITE_ACTIONS = {
    "ap-install", "ap-restore", "ap-update-pilot", "ap-purge", "ap-full-uninstall",
    "wbi-clear", "wbi-restore", "cp-install", "cp-restore", "cp-repair-restore",
}


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def fail(message):
    raise RuntimeError(message)

# AP image safety classification. The upstream per-camera preparer deliberately
# accepts unknown non-window bytes into a camera-specific baseline. That is useful
# for recovery, but unsafe as a default install path: RAMFX/menu experiments must
# not be silently rebased into a Pilot installation plan.
APPFW_BASELINE_SHA256 = "72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883"
APPFW_PILOT_PATCHED_SHA256 = "7bc8582f98c06554c2e8a84e59a60c61f4bd6501b03c099bc4355d34b02f6ce5"
RAMFX_BURST_OFFSETS = (0x37A963C, 0x37E0CD4, 0x4315DB2, 0x4373295,
                       0x43732E5, 0x4373335, 0x4373385)
RAMFX_RAW_GROUPS = (
    (0x37E0894, 0x4406848, (0x43EB038, 0x43EB0D0, 0x43EB330)),
    (0x37E089C, 0x44072A0, (0x43F4408, 0x43F44A0, 0x43F4700)),
    (0x37E08A4, 0x4407340, (0x43F4830, 0x43F48C8, 0x43F4B28)),
)


def menu_file_offset(va):
    # The menu structures live in the later PT_LOAD whose file offset is VA-0x10000;
    # low support-table addresses are already file offsets for this binary layout.
    return va - 0x10000 if va >= 0x4000000 else va


RAMFX_RAW_OFFSETS = []
for support, parent, rows in RAMFX_RAW_GROUPS:
    RAMFX_RAW_OFFSETS.append(support)
    RAMFX_RAW_OFFSETS.append(menu_file_offset(parent + 0x2B + 7))
    RAMFX_RAW_OFFSETS.extend(menu_file_offset(row + 0x1B + 7) for row in rows)
assert len(RAMFX_RAW_OFFSETS) == 15


def gate_state(image, offsets):
    values = [image[off] if off < len(image) else None for off in offsets]
    if all(value == 0 for value in values):
        return "stock"
    if all(value == 1 for value in values):
        return "patched"
    if any(value not in (0, 1) for value in values):
        return "unknown-bytes"
    return "partial"


def classify_ap_image(image, patch_map):
    """Classify the ap-prepare snapshot without trusting only its full-file hash.

    Reconstructing the baseline with the declared original bytes in the four Pilot
    windows lets us detect foreign/RAMFX non-window changes even when the Pilot
    windows themselves are stock, patched or mixed.
    """
    result = {"pilot_windows": [], "unknown_pilot_windows": [], "ramfx": {},
              "nonwindow_baseline_sha256": None, "nonwindow_stock": False}
    if len(image) != patch_map["target"]["binary_size"]:
        result["error"] = "size-mismatch"
        return result
    reconstructed = bytearray(image)
    states = []
    for entry in patch_map["patches"]:
        off = int(entry["file_offset"], 0)
        before = bytes.fromhex(entry["original_bytes"])
        after = bytes.fromhex(entry["target_bytes"])
        actual = bytes(image[off:off + len(before)])
        if actual == before:
            state = "stock"
        elif actual == after:
            state = "pilot-target"
        else:
            state = "unknown"
            result["unknown_pilot_windows"].append(entry["id"])
        states.append(state)
        result["pilot_windows"].append({"id": entry["id"], "state": state})
        reconstructed[off:off + len(before)] = before
    if all(state == "pilot-target" for state in states):
        result["pilot_state"] = "installed"
    elif all(state == "stock" for state in states):
        result["pilot_state"] = "stock"
    elif result["unknown_pilot_windows"]:
        result["pilot_state"] = "unknown-window"
    else:
        result["pilot_state"] = "mixed"
    result["nonwindow_baseline_sha256"] = sha256(reconstructed)
    result["nonwindow_stock"] = (not result["unknown_pilot_windows"] and
                                 result["nonwindow_baseline_sha256"] == APPFW_BASELINE_SHA256)
    burst = gate_state(image, RAMFX_BURST_OFFSETS)
    raw = gate_state(image, RAMFX_RAW_OFFSETS)
    result["ramfx"] = {"burst_menu": burst, "raw_menu": raw}
    active = []
    if burst != "stock":
        active.append("burst:" + burst)
    if raw != "stock":
        active.append("raw:" + raw)
    result["ramfx_evidence"] = ",".join(active) if active else "none"
    return result


def write_firmware_assessment(plan_dir, assessment):
    out = dict(assessment)
    out["schema"] = "fx30.ap-firmware-assessment.v1"
    (plan_dir / "firmware-state.json").write_text(
        json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def assess_plan_image(plan_dir):
    image_path = plan_dir / "appFw.before.so"
    if not image_path.is_file():
        fail(f"注入计划缺少 appFw.before.so，无法执行 RAMFX/Pilot 安全检测：{plan_dir}\n请重新运行 ap-prepare")
    # Classify against the canonical upstream map, not the camera-specific plan.
    # prepare-ap intentionally re-bases mixed/unknown window bytes into the plan so
    # the writer can converge; using that derived map here would misclassify a
    # recoverable mixed Pilot state as foreign non-window data and block recovery.
    patch_map = completed_map(write=False)
    assessment = classify_ap_image(image_path.read_bytes(), patch_map)
    write_firmware_assessment(plan_dir, assessment)
    print("[preflight] Pilot windows: " + assessment.get("pilot_state", "unknown") +
          "; RAMFX evidence: " + assessment.get("ramfx_evidence", "unknown") +
          "; non-window baseline: " + ("stock" if assessment.get("nonwindow_stock") else "foreign/unknown"))
    if not assessment.get("nonwindow_stock"):
        print("[警告] 检测到 RAMFX/第三方/未知 appFw 修改；后续 install/update 默认会被拒绝，除非先还原或显式人工审计强制")
    return assessment


def record_plan_runtime_state(plan_dir, state):
    record = {"schema": "fx30.plan-runtime-state.v1", "pilot_windows": state,
              "utc": datetime.now(timezone.utc).isoformat(timespec="seconds")}
    (plan_dir / "pilot-runtime-state.json").write_text(
        json.dumps(record, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def plan_runtime_state(plan_dir):
    try:
        record = json.loads((plan_dir / "pilot-runtime-state.json").read_text(encoding="utf-8"))
        return record.get("pilot_windows")
    except (OSError, ValueError):
        return None


def record_last_prepare_state(state, **fields):
    WORK.mkdir(parents=True, exist_ok=True)
    record = {"schema": "fx30.last-ap-prepare.v1", "state": state,
              "utc": datetime.now(timezone.utc).isoformat(timespec="seconds")}
    record.update(fields)
    LAST_PREPARE_STATE.write_text(json.dumps(record, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def last_prepare_state():
    try:
        return json.loads(LAST_PREPARE_STATE.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def guard_against_unverified_firmware(action):
    """Refuse to rebase RAMFX/foreign appFw bytes into a Pilot write plan.

    Recovery operations remain available. Only fresh install/update operations are
    blocked; PILOT_ALLOW_FOREIGN_APPFW=1 is an explicit developer override, not a
    supported deployment mode.
    """
    if action not in {"ap-install", "ap-update-pilot"}:
        return
    prepare_state = last_prepare_state()
    if prepare_state and prepare_state.get("state") == "already-installed-foreign":
        if os.environ.get("PILOT_ALLOW_FOREIGN_APPFW") == "1":
            print("[警告] 最近一次 ap-prepare 检测到 Pilot + 非官方 appFw 组合；PILOT_ALLOW_FOREIGN_APPFW=1，继续属于开发者自担风险操作")
        else:
            fail("最近一次 ap-prepare 检测到相机已有 Pilot hook，但 appFw 全镜像不是官方 patched hash，说明可能叠加了 RAMFX/第三方/未知修改；为避免未验证组合变砖，已拒绝 %s。先还原到 stock 或人工审计" % action)
    if action == "ap-install" and prepare_state and prepare_state.get("state") == "already-installed-clean":
        fail("最近一次 ap-prepare 已确认 Pilot AP hook 存在且镜像匹配官方 patched hash；不要重复 ap-install。请用 ap-update-pilot 或 ap-restore/ap-full-uninstall；若已经还原并要重新安装，请先重新 ap-prepare")
    plan_dir = active_plan()
    if action == "ap-install" and plan_runtime_state(plan_dir) == "installed":
        fail("该活动注入计划已在上一轮 ap-install 成功收敛为 Pilot patched 状态；不要重复写入。若相机后来被外部还原，请先重新 ap-prepare 生成新计划")
    assessment = assess_plan_image(plan_dir)
    if assessment.get("unknown_pilot_windows"):
        fail("检测到 Pilot 四窗口存在未知字节，拒绝写入；请重新运行 ap-prepare 并人工审计")
    if assessment.get("pilot_state") == "installed" and action == "ap-install":
        fail("检测到 Pilot 四窗口已经安装：不要重复 ap-install。请使用 ap-update-pilot 更新框架，或用 ap-restore/ap-full-uninstall 还原")
    if not assessment.get("nonwindow_stock"):
        detail = assessment.get("ramfx_evidence", "unknown")
        if os.environ.get("PILOT_ALLOW_FOREIGN_APPFW") == "1":
            print("[警告] 检测到非 stock/RAMFX 修改（%s），但 PILOT_ALLOW_FOREIGN_APPFW=1；继续属于开发者自担风险操作" % detail)
            return
        fail("检测到 appFw 非窗口区域不是 stock（RAMFX/第三方/未知修改，证据：%s）。为避免把未验证组合写进固件，已拒绝 %s。先还原 RAMFX/固件补丁并重新 ap-prepare；仅在人工审计后可用 PILOT_ALLOW_FOREIGN_APPFW=1 强制继续" % (detail, action))


def nul_strings(data):
    return {chunk.decode("ascii") for chunk in data.split(b"\0")
            if 4 <= len(chunk) <= 96 and all(32 <= byte < 127 for byte in chunk)}


# --- offline artifacts: runtime-completed map, writer, DSO ---

def require_upstream():
    for path in (PILOT_PY, MAP_SRC, WRITER, UPSTREAM / "tools" / "pilot_tool" / "models.py"):
        if not path.is_file():
            fail(f"上游文件缺失：{path}。先运行：{INIT}")
    data = WRITER.read_bytes()
    if b"pilot_ap_generic_v1\0" not in data or b"pilot_ap_hardened_v2\0" not in data:
        fail("上游 AP writer 缺少 generic/hardened 标记，拒绝使用")
    # FX30 runtime uses the model-specific soname. The historical upstream
    # writer defaults to /usr/lib/pilot.so; using it would patch appFw but
    # install the bootstrap under the wrong path, then fail persistent DSO
    # readback. Require the FX30-specific build before any camera operation.
    if b"/usr/lib/pilot_fx30.so" not in data:
        fail("AP writer 不是 FX30 路径构建（缺少 /usr/lib/pilot_fx30.so）；先运行 pilot/tools/build-fx30-ap-writer.sh")


def fx30_runtime_block():
    sys.path.insert(0, str(UPSTREAM / "tools"))
    from pilot_tool.models import runtime_block
    return runtime_block("fx30")


def completed_map(write=True):
    """targets/fx30/patch.json plus the runtime identity block.

    Upstream ships the FX30 map without ``runtime``; without this completion the
    flasher would silently use the legacy a6700 identity (/usr/lib/pilot.so,
    A6700 flash header), breaking the FX30 boot hook. The block comes from
    upstream models.json itself, so a future upstream map carrying a matching
    runtime is accepted as-is and any drift is refused.
    """
    source = json.loads(MAP_SRC.read_text(encoding="utf-8-sig"))
    block = fx30_runtime_block()
    existing = source.get("runtime")
    if existing is not None and existing != block:
        fail("上游 fx30 patch.json 的 runtime 与 models.json 不一致；请人工核对后再用")
    if source.get("target", {}).get("model") != "Sony ILME-FX30":
        fail("patch map 不是 FX30 目标")
    source["runtime"] = block
    if write:
        WORK.mkdir(parents=True, exist_ok=True)
        MAP_OUT.write_text(json.dumps(source, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return source


def validate_dso(data, source_label):
    if not (64 <= len(data) <= 65536):
        fail(f"{source_label}：DSO 大小 {len(data)} 超出 64..65536 字节范围")
    if data[:6] != b"\x7fELF\x02\x01" or int.from_bytes(data[18:20], "little") != 183:
        fail(f"{source_label}：不是 little-endian AArch64 ELF64")
    names = nul_strings(data)
    missing = [s for s in FX30_MARKERS if s not in names]
    if missing:
        fail(f"{source_label}：不是 FX30 框架构建（缺少 {', '.join(missing)}）")
    foreign = [s for s in FOREIGN_MARKERS if s in names]
    if foreign:
        fail(f"{source_label}：带有异物型标记 {', '.join(foreign)}，拒绝安装到 FX30")
    if b"pilot_module_model_" not in data:
        fail(f"{source_label}：缺少模块机型隔离符号")


def dso_status():
    if not DSO_DEST.is_file():
        return None
    data = DSO_DEST.read_bytes()
    return {"path": str(DSO_DEST), "size": len(data), "sha256": sha256(data),
            "pinned": sha256(data) == DSO_RELEASE_SHA256}


def install_dso(data, source_label, expected=None):
    validate_dso(data, source_label)
    digest = sha256(data)
    if expected is not None and digest != expected:
        fail(f"{source_label}：SHA-256 {digest} 与登记的 {expected} 不符")
    WORK.mkdir(parents=True, exist_ok=True)
    tmp = WORK / (DSO_DEST.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, DSO_DEST)
    return digest


def cmd_dso_download():
    url = os.environ.get("FX30_PILOT_DSO_URL", DSO_RELEASE_URL)
    print(f"下载：{url}")
    print(f"登记 SHA-256：{DSO_RELEASE_SHA256}")
    request = urllib.request.Request(url, headers={"User-Agent": "fx30-pilot-flash"})
    try:
        with urllib.request.urlopen(request, timeout=60) as response:
            data = response.read()
    except Exception as exc:
        fail(f"下载失败：{exc}\n如果 release 尚未发布，开发者可改用 dso-use-local 本地重建件")
    if len(data) > 1024 * 1024:
        fail(f"下载内容异常大（{len(data)} 字节），拒绝使用")
    digest = install_dso(data, "release 下载", expected=DSO_RELEASE_SHA256)
    print(f"[OK] pilot_fx30.so 已就位：{DSO_DEST}（{len(data)} 字节 sha256={digest}）")
    return 0


def cmd_dso_use_local(path=None):
    source = Path(path) if path else LOCAL_DSO
    if not source.is_file():
        fail(f"本地构建件缺失：{source}\n先在 WSL 运行 pilot/binaries/build-real-fx30.py（需要存档原件）")
    data = source.read_bytes()
    expected = DSO_LOCAL_SHA256 if source == LOCAL_DSO else None
    digest = install_dso(data, f"本地构建件 {source}", expected=expected)
    note = "（与发布登记一致）" if digest == DSO_RELEASE_SHA256 else "（自定义构建，未与发布登记核对）"
    print(f"[OK] pilot_fx30.so 已就位：{DSO_DEST}（{len(data)} 字节 sha256={digest}）{note}")
    return 0


def cmd_dso_check():
    status = dso_status()
    if status is None:
        print(f"框架 DSO 未就位。先运行 dso-download（发布件）或 dso-use-local（本地重建件）。")
        print(f"目标位置：{DSO_DEST}")
        return 1
    try:
        validate_dso(DSO_DEST.read_bytes(), "已就位 DSO")
        valid = "FX30 标记齐全"
    except RuntimeError as exc:
        valid = f"校验失败：{exc}"
    print(json.dumps({**status, "validation": valid,
                      "release_sha256": DSO_RELEASE_SHA256}, indent=2, ensure_ascii=False))
    return 0


# --- plan tracking ---

def new_plan_dir():
    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S")
    return WORK / f"ap-plan-{stamp}"


def set_active_plan(plan_dir):
    WORK.mkdir(parents=True, exist_ok=True)
    ACTIVE_PLAN.write_text(json.dumps({
        "plan_dir": plan_dir.name,
        "created_utc": datetime.now(timezone.utc).isoformat(timespec="seconds"),
    }, indent=2) + "\n", encoding="utf-8")


def active_plan():
    if not ACTIVE_PLAN.is_file():
        fail("没有可用的相机专属注入计划。先运行 ap-prepare（连接相机只读预检）。")
    try:
        record = json.loads(ACTIVE_PLAN.read_text(encoding="utf-8"))
        plan_dir = (WORK / record["plan_dir"]).resolve()
    except (ValueError, KeyError) as exc:
        fail(f"active-plan.json 损坏：{exc}")
    if not plan_dir.is_relative_to(WORK.resolve()):
        fail("active-plan.json 指向 flash 工作区之外，拒绝使用")
    for name in ("patch.json", "pilot.so", "pilot_ap_flash.so"):
        if not (plan_dir / name).is_file():
            fail(f"注入计划不完整（缺 {name}）：{plan_dir}\n请重新运行 ap-prepare")
    return plan_dir


# --- driver precheck (read-only, Windows) ---

def require_usb_deps():
    try:
        import usb  # noqa: F401
        import libusb_package  # noqa: F401
        import Cryptodome.Hash.SHA256  # noqa: F401
    except ImportError as exc:
        fail(f"缺少 USB 依赖（{exc}）。请通过 fx30.py 主菜单进入本功能，"
             "或使用仓库 .venv：.venv/Scripts/python.exe pilot/pilot_flash.py <命令>")


def driver_warnings(camera_required=False):
    """Return (errors, warnings) about the raw USB bindings needed by upstream flash.

    The upstream transport uses libusb-1.0: WinUSB and libusbK work, while legacy
    libusb-win32 (libusb0) breaks flashing with pipe errors. On FX30 the normal
    mass-storage device 054C:0E0E must also be raw-USB accessible because the
    service-mode handshake starts there; when it is bound to USBSTOR, camera
    operations cannot open the vendor-control/bulk endpoints. ``camera_required``
    turns the currently connected 0E0E/USBSTOR condition into an error; offline
    doctor only warns.
    """
    errors, warnings = [], []
    if os.name != "nt":
        return errors, warnings
    try:
        import fx30_driver
        rows = fx30_driver.devices()
    except Exception as exc:
        warnings.append(f"驱动状态查询失败（{exc}）；如 flashing 早期报 Pipe error 请检查 USB 驱动")
        return errors, warnings

    normal = [row for row in rows if row.pid == "0E0E" and row.present]
    for row in normal:
        bound = (row.service or "").lower()
        if bound == "usbstor":
            message = (
                "054C:0E0E 正常模式当前绑定 USBSTOR：Windows 能看到 SD 卡，但 upstream flash 无法执行 "
                "raw USB vendor-control/bulk 握手。请用本菜单的 USB: driver manage（或主菜单第 5 项）"
                "临时安装 WinUSB/libusbK；操作完成后可再恢复 USBSTOR。"
            )
            (errors if camera_required else warnings).append(message)

    service = [row for row in rows if row.pid == "0336"]
    for row in service:
        bound = (row.service or "").lower()
        if bound in ("libusb0", "libusb-win32", "libusbk0") or "libusb-win32" in row.inf:
            errors.append(
                "054C:0336 服务设备绑定了 libusb-win32（libusb0）——上游注入链会立即 Pipe error。"
                "请先用 USB 驱动管理把 0336 换成 WinUSB 或 libusbK。")
        elif row.present and not row.ready:
            message = (
                f"054C:0336 服务设备在线但驱动不可用（service={row.service or 'none'}, problem={row.problem}）。"
                "upstream 要求 WinUSB/libusbK。"
            )
            (errors if camera_required else warnings).append(message)
    if not service:
        warnings.append(
            "未发现 054C:0336 服务设备绑定。首次切服务模式时 Windows 需要已装 WinUSB/libusbK 驱动，"
            "否则会话会在认证阶段失败。可用 USB 驱动管理提前安装。")
    return errors, warnings


def precheck(action):
    errors, warnings = driver_warnings(camera_required=True)
    for warning in warnings:
        print(f"[注意] {warning}")
    if errors:
        for error in errors:
            print(f"[FAIL] {error}")
        fail("USB 驱动状态不满足注入链要求")
    if action in ("ap-prepare", "ap-install", "ap-update-pilot") and not DSO_DEST.is_file():
        fail("pilot_fx30.so 未就位。先运行 dso-download 或 dso-use-local。")
    if action.startswith(("ap-", "wbi-")) and action != "ap-prepare":
        active_plan()  # raises with guidance when missing/incomplete
    completed_map()


# --- subprocess runner with separate pilot-side logging ---

def run_logged(cmd, action):
    LOGS.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    log_path = LOGS / f"{stamp}-{action}.log"
    printable = " ".join(str(x) for x in cmd)
    with log_path.open("w", encoding="utf-8") as logf:
        logf.write(f"action: {action}\nutc: {stamp}\ncmd: {printable}\n---\n")
        proc = subprocess.Popen(
            [str(x) for x in cmd], cwd=str(UPSTREAM),
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, encoding="utf-8", errors="replace", bufsize=1,
        )
        for line in proc.stdout:
            sys.stdout.write(line)
            sys.stdout.flush()
            logf.write(line)
        rc = proc.wait()
        logf.write(f"---\nexit: {rc}\n")
    print(f"[log] {log_path}")
    run_logged.last_log_path = log_path
    return rc


# --- CP write-sequence evidence (wrapper-level guard; upstream remains unchanged) ---

def load_cp_preflight():
    if not CP_PREFLIGHT.is_file():
        return {}
    try:
        data = json.loads(CP_PREFLIGHT.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    return data if isinstance(data, dict) else {}


def save_cp_preflight(data):
    WORK.mkdir(parents=True, exist_ok=True)
    CP_PREFLIGHT.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def cp_preflight_time(entry):
    value = (entry or {}).get("utc", "")
    try:
        return datetime.fromisoformat(value.replace("Z", "+00:00"))
    except ValueError:
        return datetime.min.replace(tzinfo=timezone.utc)


def record_cp_success(action):
    """Record successful upstream read-only CP evidence used by the install guard.

    cp-check does not write upstream device state, so parse the captured upstream
    output. This is intentionally local wrapper metadata; recovery actions never
    depend on it.
    """
    import re

    log_path = getattr(run_logged, "last_log_path", None)
    if log_path is None or not log_path.is_file():
        return
    text = log_path.read_text(encoding="utf-8", errors="replace")
    now = datetime.now(timezone.utc).isoformat()
    record = load_cp_preflight()

    if action in ("cp-install", "cp-restore", "cp-repair-restore"):
        # A mutation invalidates older baseline/writer evidence. The user must
        # re-run cp-check and, for a later install, cp-writer-check in fresh sessions.
        record.pop("check", None)
        record.pop("writer-check", None)
        record["last-mutation"] = {"action": action, "utc": now, "log": str(log_path)}
    elif action == "cp-check":
        state = re.search(r"(?m)^CP state: ([A-Za-z0-9_]+)", text)
        image = re.search(r"(?m)^CP image \(/cp/cpapp-b\.bin\): \d+ bytes sha256=([0-9a-f]{64})", text)
        if state and image:
            record["check"] = {
                "utc": now, "state": state.group(1), "sha256": image.group(1), "log": str(log_path),
            }
    elif action == "cp-writer-check":
        fields = dict(re.findall(r"(?m)^([A-Za-z0-9_]+)=([^\r\n]+)$", text))
        record["writer-check"] = {"utc": now, "fields": fields, "log": str(log_path)}
    save_cp_preflight(record)


def guard_cp_install_sequence():
    """Enforce the upstream CP install order before any CP mutation is launched.

    Upstream documents the required order but leaves operators free to invoke the
    subcommands individually. This wrapper records successful read-only evidence
    and refuses cp-install when the required baseline/writer evidence is absent,
    stale, or not clean. cp-restore/cp-repair-restore intentionally remain open
    as recovery paths.
    """
    record = load_cp_preflight()
    target = completed_map()["cp"]["patch"]["target"]
    stock_sha = target["sha256"].lower()
    patched_sha = target["patched_sha256"].lower()

    check = record.get("check")
    if not check:
        fail("拒绝 cp-install：没有本机成功 cp-check 证据。先运行 CP: check，确认 baseline 与全量 SHA-256。")
    if check.get("state") == "patched" and check.get("sha256") == patched_sha:
        fail("CP 已处于 patched 目标状态；不要重复 cp-install。需要恢复时用 cp-restore。")
    if check.get("state") != "baseline" or check.get("sha256") != stock_sha:
        fail(
            "拒绝 cp-install：最新 cp-check 不是 FX30 6.01 stock baseline "
            f"(state={check.get('state')}, sha256={check.get('sha256')})。异常状态按 upstream 提示走恢复路径。"
        )

    writer = record.get("writer-check")
    if not writer:
        fail("拒绝 cp-install：缺少重新上电后的成功 cp-writer-check。请重新上电，在独立 USB 服务会话运行 CP: writer-check。")
    if cp_preflight_time(writer) <= cp_preflight_time(check):
        fail("拒绝 cp-install：cp-writer-check 早于或等于 cp-check。按 upstream 顺序重新执行：cp-check → 重新上电 → cp-writer-check。")
    fields = writer.get("fields") or {}
    expected = {"RESULT": "OK", "cp_magic": "0x4d44", "cp_ro": "0", "wbi_status": "clear"}
    mismatches = {key: (fields.get(key), want) for key, want in expected.items() if fields.get(key) != want}
    if mismatches:
        fail(
            "拒绝 cp-install：cp-writer-check 未全部合格 "
            f"{mismatches}。若 wbi_status 非 clear，按 upstream 提示先 clear-wbi，断电拔电池后重跑检查。"
        )
    print("[OK] cp-install 前置证据完整：cp-check=baseline/stock，writer-check=OK/cp_magic/cp_ro/wbi clear。")


def run_camera_action(action, yes=False, clean=False):
    if action in WRITE_ACTIONS and not yes:
        fail("写操作需要显式 --yes（fx30.py 菜单确认后才会传入）")
    require_usb_deps()
    precheck(action)
    completed_map()

    if action == "ap-prepare":
        plan_dir = new_plan_dir()
        args = ["--map", MAP_OUT, "--pilot", DSO_DEST, "--output-dir", plan_dir,
                "--transport-root", TRANSPORT, "--state-dir", STATE]
        rc = run_logged([sys.executable, str(PILOT_PY), "flash", "prepare-ap", *map(str, args)], action)
        if rc == 0 and (plan_dir / "patch.json").is_file():
            set_active_plan(plan_dir)
            assess_plan_image(plan_dir)
            record_last_prepare_state("plan-generated", plan_dir=plan_dir.name)
            print(f"[OK] 相机专属注入计划已生成并设为活动：{plan_dir}")
            print("下一步：ap-writer-check → ap-check → ap-install，每步独立会话。")
        elif rc == 0:
            before_sha = None
            log_path = getattr(run_logged, "last_log_path", None)
            if log_path and log_path.is_file():
                import re
                match = re.search(r"before sha256=([0-9a-f]{64})", log_path.read_text(encoding="utf-8", errors="replace"))
                if match:
                    before_sha = match.group(1)
            clean = before_sha == APPFW_PILOT_PATCHED_SHA256
            record_last_prepare_state("already-installed-clean" if clean else "already-installed-foreign",
                                      before_sha256=before_sha)
            print("[OK] 已检测到 Pilot 四窗口处于 target 状态：相机已有 Pilot AP hook。")
            if clean:
                print("[安全] 全镜像匹配官方 patched hash；不要重复 ap-install。更新用 ap-update-pilot，还原用 ap-restore/ap-full-uninstall。")
            else:
                print("[警告] 四窗口已是 Pilot，但全镜像不是官方 patched hash；可能叠加 RAMFX/第三方/未知修改。后续 install/update 将被拒绝。")
        elif (plan_dir / "patch.json").is_file():
            set_active_plan(plan_dir)
        return rc

    if action.startswith("cp-"):
        upstream_action = action  # cp-check / cp-writer-check / cp-install / cp-restore / cp-repair-restore
        if action == "cp-install":
            guard_cp_install_sequence()
        args = ["--map", MAP_OUT, "--transport-root", TRANSPORT, "--state-dir", STATE]
        if action in WRITE_ACTIONS:
            args.append("--yes")
        rc = run_logged([sys.executable, str(PILOT_PY), "flash", upstream_action, *map(str, args)], action)
        if rc == 0:
            record_cp_success(action)
            if action == "cp-check":
                print("[下一步] 若 state=baseline 且哈希匹配：重新上电/独立服务会话后运行 cp-writer-check；不要直接 cp-install。")
            elif action == "cp-writer-check":
                print("[下一步] 若 RESULT=OK、cp_magic=0x4d44、cp_ro=0、wbi_status=clear，才可在新的服务会话执行 cp-install。")
            elif action in ("cp-install", "cp-restore", "cp-repair-restore"):
                print("[下一步] 拔 USB → 关机 → 拔电池 ≥10 秒 → 无卡冷启动；之后用 cp-check 验证最终状态。")
        return rc

    # AP / WBI operations use the camera-specific plan copies.
    plan = active_plan()
    ap_args = ["--map", plan / "patch.json", "--writer", plan / "pilot_ap_flash.so",
               "--pilot", plan / "pilot.so", "--transport-root", TRANSPORT, "--state-dir", STATE]
    upstream_action = {
        "ap-check": "check", "ap-writer-check": "writer-check", "ap-install": "install",
        "ap-restore": "restore", "ap-update-pilot": "update-pilot", "ap-purge": "purge",
        "ap-full-uninstall": "full-uninstall", "wbi-clear": "clear-wbi", "wbi-restore": "restore-wbi",
    }[action]
    if action in WRITE_ACTIONS:
        guard_against_unverified_firmware(action)
        ap_args.append("--yes")
    if clean:
        if action not in ("ap-restore", "ap-full-uninstall"):
            fail("--clean 仅允许用于 ap-restore 或 ap-full-uninstall")
        # upstream exposes cleanup as a positional flash action, not an option.
        # Clean only the recognized Pilot staging files, then retry the requested
        # restore in the same USB session boundary.
        clean_args = ["--map", plan / "patch.json", "--writer", plan / "pilot_ap_flash.so",
                      "--pilot", plan / "pilot.so", "--transport-root", TRANSPORT,
                      "--state-dir", STATE, "--yes", "clean"]
        clean_rc = run_logged([sys.executable, str(PILOT_PY), "flash", *map(str, clean_args)], action + "-clean")
        if clean_rc != 0:
            return clean_rc
    rc = run_logged([sys.executable, str(PILOT_PY), "flash", *map(str, ap_args), upstream_action], action)
    if rc == 0 and action == "ap-install":
        record_plan_runtime_state(plan, "installed")
    elif rc == 0 and action in ("ap-restore", "ap-full-uninstall"):
        record_plan_runtime_state(plan, "stock")
    if rc == 0 and action in ("ap-install", "ap-update-pilot"):
        print("[下一步] 关机 → 拔电池 ≥5 秒 → 装回开机（upstream AP 要求；仅按电源键待机不会刷新 WBI/挂载状态），然后验收 SD 卡模块。")
    return rc


# --- offline status ---

def cmd_doctor():
    require_upstream()
    print("[OK] 上游注入链文件齐全（pilot.py / fx30 patch.json / hardened AP writer）")
    completed_map()
    print(f"[OK] runtime 补全映射：{MAP_OUT}")
    status = dso_status()
    if status is None:
        print("[--] pilot_fx30.so 未就位：dso-download（发布件）或 dso-use-local（本地重建件）")
    else:
        mark = "与发布登记一致" if status["pinned"] else "与发布登记不一致（自定义/本地件）"
        print(f"[OK] pilot_fx30.so 就位：{status['size']} 字节 sha256={status['sha256'][:16]}… {mark}")
    if ACTIVE_PLAN.is_file():
        try:
            print(f"[OK] 活动注入计划：{active_plan()}")
        except RuntimeError as exc:
            print(f"[--] 注入计划异常：{exc}")
    else:
        print("[--] 尚无相机专属注入计划（ap-prepare 生成）")
    cp_record = load_cp_preflight()
    cp_check = cp_record.get("check")
    cp_writer = cp_record.get("writer-check")
    if cp_check:
        print(f"[OK] CP install 前置 cp-check：state={cp_check.get('state')} sha256={str(cp_check.get('sha256'))[:16]}…")
    else:
        print("[--] CP install 前置 cp-check：无（cp-install 前必须重新执行）")
    if cp_writer:
        fields = cp_writer.get("fields") or {}
        print(f"[OK] CP install 前置 writer-check：RESULT={fields.get('RESULT')} wbi_status={fields.get('wbi_status')}")
    else:
        print("[--] CP install 前置 writer-check：无（cp-check 后重新上电执行）")
    errors, warnings = driver_warnings()
    for warning in warnings:
        print(f"[注意] {warning}")
    for error in errors:
        print(f"[FAIL] {error}")
    print(f"状态目录：{STATE}\n操作日志：{LOGS}")
    print("本工具所有主机侧状态都在 pilot/local/ 下；不写 ramfx 会话目录、dumps/ 或 reference/。")
    return 1 if errors else 0


def cmd_plan():
    print("""FX30 Pilot 框架注入 / 还原流程（按 upstream 顺序，高风险）

0. 离线准备
  doctor            检查上游链、DSO、patch map runtime 身份与 USB 驱动绑定
  map-check         核对 /usr/lib/pilot_fx30.so、FX30PILOTFLASH 等 runtime 字段
  dso-download      从发布页下载 pilot_fx30.so（钉死 SHA-256）
  dso-use-local     或用 pilot/binaries/real/ 本地重建件（开发者）
  USB 驱动          normal 054C:0E0E 和 service 054C:0336 都必须可 raw USB 访问；
                    Windows 不能用 libusb-win32/libusb0，0E0E 也不能停在 USBSTOR

1. AP hook/DSO 注入（每步独立 USB 服务会话）
  ap-prepare        只读预检：读相机 AP，检测 stock/RAMFX/已有 Pilot，生成相机专属计划
  ap-writer-check   只读：机内 writer mode=check
  ap-check          只读：AP / 常驻 DSO 哈希状态
  ap-install        写入：四窗口 hook + /usr/lib/pilot_fx30.so + 清 WBI2（自动备份）
  ap-update-pilot   写入：只原子替换常驻 DSO（不动 appFw.so / WBI2）
  成功后            关机 → 拔电池 ≥5 秒 → 冷启动（upstream AP 要求）

2. CP UIPC v4（仅在需要 cp_mem 代码补丁能力时；直改 cpapp-b.bin）
  cp-check          只读：必须 baseline，且全量 SHA-256 匹配 FX30 6.01 stock
  重新上电/独立会话
  cp-writer-check   只读：必须 RESULT=OK、cp_magic=0x4d44、cp_ro=0、wbi_status=clear
  cp-install        写入：UIPC v4 hook+handler（自动整镜像备份；wrapper 会强制核对上述前置证据）
  成功后            拔 USB → 关机 → 拔电池 ≥10 秒 → 无卡冷启动
  cp-check          验证 patched、window_mask=0x3、全量 patched SHA-256 匹配

3. WBI / 还原
  wbi-clear         对应 upstream clear-wbi；仅按 upstream 提示使用，备份并清零 WBI2 头（512B）
  wbi-restore       对应 upstream restore-wbi；设备头全零时回写 WBI2 头
  ap-restore        还原 AP 四个原始窗口并清 WBI2
  ap-full-uninstall 还原 + 清除 pilot 文件，完全卸载
  cp-restore        还原 stock CP 镜像
  cp-repair-restore mixed/corrupt 异常状态下的守卫式修复还原；unknown 状态拒绝写

断点续作：AP install/restore 中断后直接重跑同一命令；check 报 mixed 属中间态。
CP 写失败若出现 mixed_danger_w0_only/corrupt_windows：保持供电与 USB，不关机，
立即按 upstream 提示执行 cp-repair-restore。CP patch 不能靠拔 SD 卡绕过。

本地附加护栏（不改 upstream）：ap-prepare 重构四窗口外 appFw baseline，检测到
RAMFX 持久补丁/未知非窗口修改/已有 Pilot 后重复 install 时拒绝 AP install/update；
cp-install 前强制要求最新 cp-check 和 writer-check 证据。恢复/还原入口不关闭。""")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("plan", help="show the injection/restore workflow")
    commands.add_parser("doctor", help="offline self-check (no camera)")
    commands.add_parser("map-check", help="verify the runtime-completed FX30 patch map")
    commands.add_parser("dso-download", help="download pilot_fx30.so from the pinned release")
    local = commands.add_parser("dso-use-local", help="install the locally rebuilt pilot_fx30.so")
    local.add_argument("path", nargs="?", default=None, help="optional custom DSO path")
    commands.add_parser("dso-check", help="report the staged framework DSO")
    for name in sorted(CAMERA_ACTIONS):
        cmd = commands.add_parser(name)
        cmd.add_argument("--yes", action="store_true", help="confirm a write operation")
        cmd.add_argument("--clean", action="store_true", help="清理上次失败留下的已识别 staging 文件；仅限 restore/uninstall")
    args = parser.parse_args()

    try:
        if args.command == "plan":
            return cmd_plan()
        require_upstream()
        if args.command == "doctor":
            return cmd_doctor()
        if args.command == "map-check":
            completed_map()
            block = fx30_runtime_block()
            print(f"[OK] runtime 补全映射有效：{MAP_OUT}")
            print(f"  model={block['model_id']} dso={block['dso_path']} header={block['flash_header'].strip()}")
            return 0
        if args.command == "dso-download":
            return cmd_dso_download()
        if args.command == "dso-use-local":
            return cmd_dso_use_local(args.path)
        if args.command == "dso-check":
            return cmd_dso_check()
        return run_camera_action(args.command, yes=args.yes, clean=args.clean)
    except (OSError, ValueError, KeyError, RuntimeError) as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
