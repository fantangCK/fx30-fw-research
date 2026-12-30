#!/usr/bin/env python3
"""FX30 Pilot framework firmware injection and restore (AP / CP / WBI).

Wraps the upstream Pilot flashing toolchain (pilot/upstream/tools/pilot.py flash)
with FX30 6.01 specifics baked in:

- completes the missing ``runtime`` block in upstream targets/fx30/patch.json
  (generated from upstream models.json — without it the flasher would fall back
  to the legacy a6700 identity and stage the DSO at the wrong path);
- builds the FX30 AP writer and framework DSO from the pinned upstream source;
  uses the CP writer shipped in that same submodule;
- fixes all host-side state under pilot/local/ (device/state, backups, plan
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
import re
import subprocess
import sys
import tempfile
from datetime import datetime, timedelta, timezone
from pathlib import Path

PILOT_DIR = Path(__file__).resolve().parent
ROOT = PILOT_DIR.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(PILOT_DIR / "tools"))
import local_paths as paths

UPSTREAM = PILOT_DIR / "upstream"
PILOT_PY = UPSTREAM / "tools" / "pilot.py"
TRANSPORT = UPSTREAM / "patch"
MAP_SRC = UPSTREAM / "targets" / "fx30" / "patch.json"
CP_WRITER = TRANSPORT / "pilot_cp_flash.so"
INIT = "git submodule update --init --recursive pilot/upstream"

WORK = paths.checked("device", "flash")
WRITER = WORK / "pilot_ap_flash.so"
# FX30 6.01, upstream 827b900; review all three identities on upstream upgrades.
AP_WRITER_SHA256 = "7c388eb2eb26e6f5d810d5fa252492e5eec0e242d8600ddc4798deafeb169530"
CP_WRITER_SHA256 = "10147e91eab2c25e59b849e8fd425ead53c94a33d7c269f2a1aa7f1aafbb6f9a"
MAP_SHA256 = "210b58cbb055ab13087b5fb9ef2f8dcb3fd0bdc4330427b62d3f6c5a4a69de9e"
CP_CHECK_LIFETIME = timedelta(minutes=30)
LOGS = paths.checked("logs", "flash")
STATE = paths.checked("device", "state")
MAP_OUT = WORK / "fx30-patch-runtime.json"
DSO_DEST = WORK / "upstream" / "pilot_fx30.so"
CP_PREFLIGHT = WORK / "cp-preflight.json"
ACTIVE_PLAN = WORK / "active-plan.json"
LAST_PREPARE_STATE = WORK / "last-ap-prepare-state.json"
LOCAL_DSO = UPSTREAM / "build" / "pilot_fx30.so"
UPSTREAM_COMMIT = "827b900199ba74097aa2d82a7f40c52d79c9abd2"
DSO_SHA256 = "362ea43a1e51816560bbedf89441d96504efe51a430230c1609f03c8e244f1aa"
DSO_BYTES = 51880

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
        print("[警告] 检测到 RAMFX/第三方/未知 appFw 修改；后续 install/update 会被拒绝，请先核对并恢复原厂基线")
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
    atomic_write(LAST_PREPARE_STATE, (json.dumps(record, indent=2, ensure_ascii=False) + "\n").encode())


def last_prepare_state():
    try:
        return json.loads(LAST_PREPARE_STATE.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def verify_install_plan(plan_dir, *, prior_to_update=False):
    """Only a stock, reproducible FX30 plan may be used for install/update."""
    canonical = completed_map(write=False)
    plan = json.loads((plan_dir / "patch.json").read_text(encoding="utf-8"))
    target = {key: canonical["target"][key] for key in
              ("model", "firmware", "binary_size", "binary_sha256", "patched_binary_sha256")}
    windows = [{k: entry[k] for k in ("id", "file_offset", "length", "original_bytes", "target_bytes")}
               for entry in canonical["patches"]]
    if (plan.get("schema") != canonical["schema"] or plan.get("runtime") != canonical["runtime"]
            or plan.get("target") != target or plan.get("patches") != windows):
        fail("AP 计划与 FX30 6.01 原厂基线、四窗口或 runtime 不符，拒绝安装/更新")
    for name, field, expected in (("pilot.so", "pilot_dso", DSO_SHA256),
                                  ("pilot_ap_flash.so", "flash_writer", AP_WRITER_SHA256)):
        data = (plan_dir / name).read_bytes()
        # An older DSO is evidence only, never an update payload. Its plan and
        # copy must still agree before preparing a separate upstream plan.
        digest = sha256(data)
        require_pin = not (prior_to_update and field == "pilot_dso")
        if (require_pin and digest != expected) or plan.get(field) != {"size_bytes": len(data), "sha256": digest}:
            fail(f"活动计划 {name} 与登记哈希或计划元数据不一致，拒绝安装/更新")


def guard_against_unverified_firmware(action, plan_dir):
    # Keep recovery independent from install/update preconditions.
    if action not in {"ap-install", "ap-update-pilot"}:
        return
    latest = last_prepare_state() or {}
    generated = latest.get("state") == "plan-generated" and latest.get("plan_dir") == plan_dir.name
    installed = (action == "ap-update-pilot" and latest.get("state") == "already-installed-clean"
                 and latest.get("plan_dir") == plan_dir.name)
    if not (generated or installed):
        fail("最近一次 ap-prepare 未生成匹配的可安装计划或已安装 Pilot，请先复核相机与原始计划")
    if action == "ap-update-pilot" and (not installed or latest.get("before_sha256") != APPFW_PILOT_PATCHED_SHA256):
        fail("更新 DSO 前需单独运行 ap-prepare，只接受已核对的官方 patched AP。")
    if action == "ap-update-pilot":
        when = datetime.fromisoformat(latest["utc"])
        now = datetime.now(timezone.utc)
        if when.tzinfo is None or not (now - timedelta(minutes=30) <= when <= now):
            fail("AP 检查已过期，更新前请重新运行 ap-prepare")
    if action == "ap-install" and plan_runtime_state(plan_dir) == "installed":
        fail("此计划已安装，拒绝重复 ap-install。还原后请重新 ap-prepare。")
    assessment = assess_plan_image(plan_dir)
    if assessment.get("pilot_state") != "stock" or not assessment["nonwindow_stock"]:
        fail("AP 前像不是原厂基线（已有 Pilot、混合窗口或 RAMFX/未知修改）；拒绝安装/更新。")
    verify_install_plan(plan_dir, prior_to_update=installed)


def upstream_update_plan(previous):
    """Recreate the plan from verified stock input; never edit the recovery copy."""
    if sha256((previous / "pilot.so").read_bytes()) == DSO_SHA256:
        verify_install_plan(previous)
        return previous
    sys.path.insert(0, str(TRANSPORT))
    from prepare_ap import prepare
    image = (previous / "appFw.before.so").read_bytes()
    if sha256(image) != APPFW_BASELINE_SHA256:
        fail("只可从已验证的原厂 AP 前像生成 DSO 更新计划")
    dest = new_plan_dir()
    prepare(completed_map(write=False), image, DSO_DEST.read_bytes(), dest,
            (previous / "pilot_ap_flash.so").read_bytes())
    verify_install_plan(dest)
    return dest


def nul_strings(data):
    return {chunk.decode("ascii") for chunk in data.split(b"\0")
            if 4 <= len(chunk) <= 96 and all(32 <= byte < 127 for byte in chunk)}


# --- offline artifacts: runtime-completed map, writer, DSO ---

def require_upstream():
    for path in (PILOT_PY, MAP_SRC, UPSTREAM / "tools" / "pilot_tool" / "models.py"):
        if not path.is_file():
            fail(f"上游文件缺失：{path}。先运行：{INIT}")

    git = ["git", "-C", str(UPSTREAM), "-c", "core.filemode=false", "-c", "core.safecrlf=false"]
    head = subprocess.check_output([*git, "rev-parse", "HEAD"], text=True).strip()
    if head != UPSTREAM_COMMIT or subprocess.run([
            *git, "diff", "--quiet", "HEAD", "--", "patch", "models.json", "targets/fx30", "tools"], check=False).returncode:
        fail(f"需要干净的 Himpq/Pilot {UPSTREAM_COMMIT}，请先核对子模块，不自动覆盖本地改动。")


def require_ap_writer(path):
    if not path.is_file() or sha256(path.read_bytes()) != AP_WRITER_SHA256:
        fail(f"FX30 AP writer 缺失或哈希不符：{path}。在 WSL 运行 bash pilot/tools/build-fx30-ap-writer.sh，核对编译器与版本。")


def require_cp_writer():
    if not CP_WRITER.is_file() or sha256(CP_WRITER.read_bytes()) != CP_WRITER_SHA256:
        fail(f"CP writer 缺失或哈希不符：{CP_WRITER}。检查 pilot/upstream 子模块版本。")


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
    identity = {key: source[key] for key in ("target", "patches", "cp", "runtime")}
    if sha256(json.dumps(identity, sort_keys=True).encode()) != MAP_SHA256:
        fail("FX30 6.01 AP/CP 窗口、目标哈希或 runtime 已变更；请核对 upstream 版本")
    if write:
        atomic_write(MAP_OUT, (json.dumps(source, indent=2, ensure_ascii=False) + "\n").encode())
    return source


def validate_dso(data, source_label):
    if not (64 <= len(data) <= 65536):
        fail(f"{source_label}：DSO 大小 {len(data)} 超出 64..65536 字节范围")
    if data[:6] != b"\x7fELF\x02\x01" or int.from_bytes(data[18:20], "little") != 183:
        fail(f"{source_label}：不是 little-endian AArch64 ELF64")
    names = nul_strings(data)
    runtime = fx30_runtime_block()
    required = [runtime[k] for k in ("marker_symbol", "mount_callback_symbol", "get_api_symbol", "module_model_symbol", "dso_soname")]
    missing = [s for s in required if s not in names]
    if missing:
        fail(f"{source_label}：不是 FX30 框架构建（缺少 {', '.join(missing)}）")
    foreign = [s for s in runtime["foreign_marker_symbols"] if s in names]
    if foreign:
        fail(f"{source_label}：带有异物型标记 {', '.join(foreign)}，拒绝安装到 FX30")


def validate_upstream_dso(data, source_label):
    validate_dso(data, source_label)
    if len(data) != DSO_BYTES or sha256(data) != DSO_SHA256:
        fail(f"{source_label}：SHA-256 {sha256(data)} 与 upstream 构建登记 {DSO_SHA256} 不符")


def atomic_write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as stage:
        tmp = Path(stage) / path.name
        tmp.write_bytes(data)
        os.replace(tmp, path)


def install_dso(data, source_label):
    validate_upstream_dso(data, source_label)
    atomic_write(DSO_DEST, data)
    return sha256(data)


def cmd_dso_build():
    cmd = ["bash", "pilot/tools/build-fx30-framework.sh"]
    if os.name == "nt":
        cmd = ["wsl.exe", "-d", "Ubuntu", "--", *cmd]
    return subprocess.run(cmd, cwd=ROOT, check=False).returncode


def cmd_dso_use_local(path=None):
    source = Path(path) if path else LOCAL_DSO
    if not source.is_file():
        fail(f"缺少 upstream 构建件：{source}。先运行 dso-build。")
    digest = install_dso(source.read_bytes(), str(source))
    print(f"[OK] pilot_fx30.so 已就位：{DSO_DEST} sha256={digest}")
    return 0


def cmd_dso_check():
    try:
        data = DSO_DEST.read_bytes()
        validate_upstream_dso(data, str(DSO_DEST))
    except (OSError, RuntimeError) as exc:
        print(f"[FAIL] {exc}。请运行 dso-build，或用 dso-use-local 指定相同的 upstream 构建件。")
        return 1
    print(f"[OK] FX30 DSO 标记与 upstream 构建哈希匹配：{DSO_DEST} ({len(data)} bytes sha256={sha256(data)})")
    return 0


# --- plan tracking ---

def new_plan_dir():
    # Upstream requires an absent output path. Reserve its parent atomically;
    # the leaf must also be unique for the last-prepare identity comparison.
    run = paths.allocate_run(WORK / "ap_plans")
    return run / ("ap_plan_" + run.name[4:])


def set_active_plan(plan_dir):
    atomic_write(ACTIVE_PLAN, (json.dumps({
        "plan_dir": plan_dir.relative_to(WORK).as_posix(),
        "created_utc": datetime.now(timezone.utc).isoformat(timespec="seconds"),
    }, indent=2) + "\n").encode())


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
        import Cryptodome.Hash.SHA256  # noqa: F401
        import libusb_package  # noqa: F401
        import usb  # noqa: F401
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
    except Exception as exc:  # noqa: BLE001 - advisory PnP query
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
    if action.startswith("cp-"):
        require_cp_writer()
    if action == "ap-prepare":
        require_ap_writer(WRITER)
    if action in ("ap-prepare", "ap-install", "ap-update-pilot"):
        validate_upstream_dso(DSO_DEST.read_bytes(), str(DSO_DEST))


# --- subprocess runner with separate pilot-side logging ---

def run_logged(cmd, action):
    LOGS.mkdir(parents=True, exist_ok=True)
    log_path = paths.allocate_run(LOGS) / (action.replace("-", "_") + ".log")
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
    atomic_write(CP_PREFLIGHT, (json.dumps(data, indent=2, ensure_ascii=False) + "\n").encode())


def cp_preflight_time(entry):
    try:
        stamp = datetime.fromisoformat(entry["utc"].replace("Z", "+00:00"))
        if stamp.tzinfo is not None:
            return stamp
    except (KeyError, AttributeError, ValueError, TypeError):
        pass
    fail("CP 检查时间无效，请重新执行 cp-check 和 cp-writer-check")


def invalidate_cp_preflight(action):
    # Invalidate *before* opening USB: a failed/aborted check or partial write must
    # never leave the previous successful sequence usable.
    record = load_cp_preflight()
    record.pop("writer-check", None)
    if action != "cp-writer-check":
        record.pop("check", None)
    save_cp_preflight(record)


def one_match(text, pattern):
    hits = re.findall(pattern, text, re.MULTILINE)
    if len(hits) != 1:
        fail(f"未找到唯一的检查结果：{pattern}。请核对日志，不要继续安装。")
    return hits[0]


def verify_ap_check(text, expect):
    digest = one_match(text, r"^appFw\.so: 79032104 bytes sha256=([0-9a-f]{64})$")
    state = one_match(text, r"^state: (\w+) profile=stock$")
    bootstrap = one_match(text, r"^persistent bootstrap: (.+)$")
    if expect == "baseline":
        wanted = (APPFW_BASELINE_SHA256, "absent (clean stock)")
    else:
        wanted = (APPFW_PILOT_PATCHED_SHA256, f"{DSO_BYTES} bytes sha256={DSO_SHA256}")
    if state != expect or (digest, bootstrap) != wanted:
        fail(f"AP 或常驻 DSO 不符合 {expect} 预期；停止完整安装。")


def writer_fields(text):
    pairs = re.findall(r"(?m)^[ \t]*([A-Za-z0-9_]+)=([^\r\n]+)$", text)
    if len(dict(pairs)) != len(pairs):
        fail("writer-check 存在重复字段，拒绝使用")
    return dict(pairs)


def verify_writer(fields, cp):
    expected = {"RESULT": "OK", "mode": "check", "state": "baseline", "window_mask": "0x0"}
    if not isinstance(fields, dict):
        fail("writer-check 字段损坏，请重新检查")
    if cp:
        target = completed_map(write=False)["cp"]["patch"]["target"]
        expected.update(cp_size=str(target["size_bytes"]), cp_statfs_rc="0", cp_magic="0x4d44",
                        cp_ro="0", wbi_status="clear")
    mismatches = {k: (fields.get(k), value) for k, value in expected.items() if fields.get(k) != value}
    if mismatches:
        fail(f"writer-check 未全部合格：{mismatches}。请核对日志。")


def verify_cp_check(check, expect):
    target = completed_map(write=False)["cp"]["patch"]["target"]
    digest, mask = ((target["sha256"], "0x0") if expect == "baseline" else (target["patched_sha256"], "0x3"))
    if (check.get("state") != expect or check.get("sha256") != digest or check.get("window_mask") != mask
            or check.get("size") != target["size_bytes"] or not check.get("clean")):
        fail(f"CP 状态、大小、哈希、窗口或 staging 不符合 {expect} 预期，请核对日志。")


def record_cp_success(action, expect=None):
    log_path = run_logged.last_log_path
    text = log_path.read_text(encoding="utf-8", errors="replace")
    entry = {"utc": datetime.now(timezone.utc).isoformat(), "log": str(log_path)}
    record = load_cp_preflight()
    if action == "cp-check":
        state, mask = one_match(text, r"^CP state: (\w+) \(window_mask=(0x[0-9a-f]+)\)$")
        size, digest = one_match(text, r"^CP image \(/cp/cpapp-b\.bin\): (\d+) bytes sha256=([0-9a-f]{64})$")
        entry.update(state=state, window_mask=mask, size=int(size), sha256=digest,
                     clean="staging files: clean" in text.splitlines() and "staging leftovers:" not in text)
        if expect:
            verify_cp_check(entry, expect)
        record.pop("writer-check", None)
        record["check"] = entry
    elif action == "cp-writer-check":
        entry["fields"] = writer_fields(text)
        if expect:
            verify_writer(entry["fields"], cp=True)
        record["writer-check"] = entry
    else:
        record = {"last-mutation": {"action": action, **entry}}
    save_cp_preflight(record)


def guard_cp_install_sequence():
    record = load_cp_preflight()
    check, writer = record.get("check"), record.get("writer-check")
    if not isinstance(check, dict) or not check:
        fail("拒绝 cp-install：请先运行 cp-check，确认 baseline 与全量 SHA-256。")
    if check.get("state") == "patched":
        fail("CP 已报告 patched；不要重复 cp-install。请核对目标哈希。")
    verify_cp_check(check, "baseline")
    if not isinstance(writer, dict) or not writer:
        fail("拒绝 cp-install：缺少重新上电后的成功 cp-writer-check。")
    start, end = cp_preflight_time(check), cp_preflight_time(writer)
    now = datetime.now(timezone.utc)
    if not (now - CP_CHECK_LIFETIME <= start < end <= now):
        fail("CP 证据超时或时序不符。请在 30 分钟内重新执行：cp-check → 重新上电 → cp-writer-check。")
    verify_writer(writer.get("fields") or {}, cp=True)
    print("[OK] CP 前置证据符合安装要求。")


def run_camera_action(action, yes=False, clean=False, expect=None):
    if action in WRITE_ACTIONS and not yes:
        fail("写操作需要显式 --yes（fx30.py 菜单确认后才会传入）")
    if clean and action not in ("ap-restore", "ap-full-uninstall"):
        fail("--clean 仅允许用于 ap-restore 或 ap-full-uninstall")
    if action == "ap-prepare":
        record_last_prepare_state("incomplete")
    if action == "cp-install":
        guard_cp_install_sequence()
    if action.startswith("cp-") or action in WRITE_ACTIONS or action == "ap-prepare":
        invalidate_cp_preflight(action)
    require_usb_deps()
    precheck(action)
    completed_map()

    if action == "ap-prepare":
        plan_dir = new_plan_dir()
        args = ["--map", MAP_OUT, "--writer", WRITER, "--pilot", DSO_DEST, "--output-dir", plan_dir,
                "--transport-root", TRANSPORT, "--state-dir", STATE]
        rc = run_logged([sys.executable, str(PILOT_PY), "flash", "prepare-ap", *map(str, args)], action)
        if rc == 0 and (plan_dir / "patch.json").is_file():
            assessment = assess_plan_image(plan_dir)
            if assessment.get("pilot_state") == "stock" and assessment.get("nonwindow_stock"):
                verify_install_plan(plan_dir)
            elif expect or ACTIVE_PLAN.is_file():
                fail(f"AP 并非原厂基线，不替换活动计划。保留现场副本：{plan_dir}")
            else:
                # No previous recovery plan: preserve access to the upstream restore path.
                set_active_plan(plan_dir)
                record_last_prepare_state("recovery-only", plan_dir=plan_dir.name)
                fail(f"非原厂计划仅供恢复核对，不可用于安装或更新：{plan_dir}")
            set_active_plan(plan_dir)
            record_last_prepare_state("plan-generated", plan_dir=plan_dir.name)
            print(f"[OK] 相机专属注入计划已生成并设为活动：{plan_dir}")
            print("下一步：ap-writer-check → ap-check → ap-install，每步独立会话。")
        elif rc == 0:
            log = run_logged.last_log_path.read_text(encoding="utf-8", errors="replace")
            if "AP patch windows already match the target; no preparation files created." not in log.splitlines():
                fail("未生成计划且上游未确认已安装，停止并保留原计划。")
            before_sha = one_match(log, r"^before sha256=([0-9a-f]{64})$")
            clean = before_sha == APPFW_PILOT_PATCHED_SHA256
            previous = active_plan().name if clean and ACTIVE_PLAN.is_file() else None
            record_last_prepare_state("already-installed-clean" if clean else "already-installed-foreign",
                                      before_sha256=before_sha, plan_dir=previous)
            print("[OK] 已检测到 Pilot 四窗口处于 target 状态：相机已有 Pilot AP hook。")
            if clean:
                print("[安全] 全镜像匹配官方 patched hash；不要重复 ap-install。更新用 ap-update-pilot，还原用 ap-restore/ap-full-uninstall。")
            else:
                print("[警告] 四窗口已是 Pilot，但全镜像不是官方 patched hash；可能叠加 RAMFX/第三方/未知修改。后续 install/update 将被拒绝。")
            if expect:
                fail("未生成新的原厂计划，停止完整安装。请核对已有 Pilot 状态。")
        return rc

    if action.startswith("cp-"):
        upstream_action = action  # cp-check / cp-writer-check / cp-install / cp-restore / cp-repair-restore
        args = ["--map", MAP_OUT, "--transport-root", TRANSPORT, "--state-dir", STATE]
        if action in WRITE_ACTIONS:
            args.append("--yes")
        rc = run_logged([sys.executable, str(PILOT_PY), "flash", upstream_action, *map(str, args)], action)
        if rc == 0:
            record_cp_success(action, expect)
            if action == "cp-check" and expect != "patched":
                print("[下一步] 若 state=baseline 且哈希匹配：重新上电/独立服务会话后运行 cp-writer-check；不要直接 cp-install。")
            elif action == "cp-writer-check":
                print("[下一步] 若 RESULT=OK、cp_magic=0x4d44、cp_ro=0、wbi_status=clear，才可在新的服务会话执行 cp-install。")
            elif action in ("cp-install", "cp-restore", "cp-repair-restore"):
                print("[下一步] 拔 USB → 关机 → 拔电池 ≥10 秒 → 无卡冷启动；之后用 cp-check 验证最终状态。")
        return rc

    # AP / WBI operations use the camera-specific plan copies.
    plan = active_plan()
    if action != "ap-check":
        require_ap_writer(plan / "pilot_ap_flash.so")
    guard_against_unverified_firmware(action, plan)
    if action in ("ap-update-pilot", "ap-restore", "ap-full-uninstall", "ap-purge"):
        # Consume the installed-state readback before any write, even if USB fails.
        record_last_prepare_state("write-attempted", action=action, plan_dir=plan.name)
    if action == "ap-update-pilot":
        plan = upstream_update_plan(plan)
    ap_args = ["--map", plan / "patch.json", "--writer", plan / "pilot_ap_flash.so",
               "--pilot", plan / "pilot.so", "--transport-root", TRANSPORT, "--state-dir", STATE]
    upstream_action = {
        "ap-check": "check", "ap-writer-check": "writer-check", "ap-install": "install",
        "ap-restore": "restore", "ap-update-pilot": "update-pilot", "ap-purge": "purge",
        "ap-full-uninstall": "full-uninstall", "wbi-clear": "clear-wbi", "wbi-restore": "restore-wbi",
    }[action]
    if action in WRITE_ACTIONS:
        ap_args.append("--yes")
    if clean:
        # upstream exposes cleanup as a positional flash action, not an option.
        # Clean only the recognized Pilot staging files before the restore.
        clean_args = ["--map", plan / "patch.json", "--writer", plan / "pilot_ap_flash.so",
                      "--pilot", plan / "pilot.so", "--transport-root", TRANSPORT,
                      "--state-dir", STATE, "--yes", "clean"]
        clean_rc = run_logged([sys.executable, str(PILOT_PY), "flash", *map(str, clean_args)], action + "-clean")
        if clean_rc != 0:
            return clean_rc
    rc = run_logged([sys.executable, str(PILOT_PY), "flash", *map(str, ap_args), upstream_action], action)
    if rc == 0 and (expect or action == "ap-check"):
        text = run_logged.last_log_path.read_text(encoding="utf-8", errors="replace")
        if action == "ap-check" and expect:
            verify_ap_check(text, expect)
        elif action == "ap-check" and "state: patched" in text:
            verify_ap_check(text, "patched")
        elif action == "ap-writer-check":
            verify_writer(writer_fields(text), cp=False)
    if rc == 0 and action in ("ap-install", "ap-update-pilot"):
        record_plan_runtime_state(plan, "installed")
        if action == "ap-update-pilot":
            set_active_plan(plan)
    elif rc == 0 and action in ("ap-restore", "ap-full-uninstall"):
        record_plan_runtime_state(plan, "stock")
    if rc == 0 and action in ("ap-install", "ap-update-pilot"):
        print("[下一步] 关机 → 拔电池 ≥5 秒 → 装回开机（upstream AP 要求；仅按电源键待机不会刷新 WBI/挂载状态），然后验收 SD 卡模块。")
    return rc


# --- offline status ---

def cmd_doctor():
    require_ap_writer(WRITER)
    require_cp_writer()
    print(f"[OK] Himpq/Pilot {UPSTREAM_COMMIT}：FX30 AP / CP writer 哈希匹配")
    completed_map()
    print(f"[OK] runtime 补全映射：{MAP_OUT}")
    dso_rc = cmd_dso_check()
    if ACTIVE_PLAN.is_file():
        try:
            plan = active_plan()
            verify_install_plan(plan, prior_to_update=True)
            if sha256((plan / "appFw.before.so").read_bytes()) != APPFW_BASELINE_SHA256:
                fail("活动计划 AP 前像不是官方原厂哈希")
            print(f"[OK] 历史计划文件完整（非当前相机状态）：{plan}")
            if sha256((plan / "pilot.so").read_bytes()) != DSO_SHA256:
                print("[注意] 历史计划使用旧 DSO，不能用于首次安装。更新前请单独运行 ap-prepare 核对相机。")
        except (RuntimeError, OSError, ValueError, KeyError) as exc:
            print(f"[注意] 历史计划不可用于首次安装：{exc}")
    else:
        print("[--] 尚无相机专属注入计划（ap-prepare 生成）")
    try:
        guard_cp_install_sequence()
    except RuntimeError as exc:
        print(f"[--] CP 历史检查不可用于安装：{exc}")
    errors, warnings = driver_warnings()
    for warning in warnings:
        print(f"[注意] {warning}")
    for error in errors:
        print(f"[FAIL] {error}")
    print(f"状态目录：{STATE}\n操作日志：{LOGS}")
    print("本工具所有主机侧状态都在 pilot/local/ 下；不写 ramfx 会话目录、dumps/ 或 reference/。")
    return 1 if errors else dso_rc


def cmd_plan():
    print("""FX30 Pilot 框架注入 / 还原流程（按 upstream 顺序，高风险）

0. 离线准备
  dso-build         在 WSL 从锁定的 Himpq/Pilot 构建 FX30 AP writer 和 DSO，不修改 upstream
  map-check         核对 /usr/lib/pilot_fx30.so、FX30PILOTFLASH 等 runtime 字段
  dso-use-local     或指定本地同一 upstream 构建件路径（钉死 SHA-256）
  doctor            核验 AP/CP writer、DSO、映射、历史计划及 USB 驱动绑定
  USB 驱动          normal 054C:0E0E 和 service 054C:0336 都必须可 raw USB 访问；
                    Windows 不能用 libusb-win32/libusb0，0E0E 也不能停在 USBSTOR

1. AP hook/DSO 注入（每步独立 USB 服务会话）
  ap-prepare        只读预检：读相机 AP，检测 stock/RAMFX/已有 Pilot，生成相机专属计划
  ap-writer-check   只读：机内 writer mode=check
  ap-check          只读：AP / 常驻 DSO 哈希状态
  ap-install        写入：四窗口 hook + /usr/lib/pilot_fx30.so + 清 WBI2（自动备份）
  ap-update-pilot   写入：只原子替换常驻 DSO（不动 appFw.so / WBI2）
  成功后            关机 → 拔电池 ≥5 秒 → 冷启动，ap-check 复核 AP 和 DSO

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
cp-install 前强制要求 30 分钟内依次完成 cp-check 和 writer-check，失败后重新检查。恢复/还原入口不关闭。""")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("plan", help="show the injection/restore workflow")
    commands.add_parser("doctor", help="offline self-check (no camera)")
    commands.add_parser("map-check", help="verify the runtime-completed FX30 patch map")
    commands.add_parser("dso-build", help="build FX30 AP writer and DSO from pinned upstream")
    local = commands.add_parser("dso-use-local", help="stage an identical upstream build of pilot_fx30.so")
    local.add_argument("path", nargs="?", default=None, help="local upstream DSO path")
    commands.add_parser("dso-check", help="report the staged framework DSO")
    for name in sorted(CAMERA_ACTIONS):
        cmd = commands.add_parser(name)
        if name in ("ap-check", "cp-check", "ap-prepare", "ap-writer-check", "cp-writer-check"):
            choices = ("baseline", "patched") if name in ("ap-check", "cp-check") else ("baseline",)
            cmd.add_argument("--expect", choices=choices, help="require this state for the install wizard")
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
        if args.command == "dso-build":
            return cmd_dso_build()
        if args.command == "dso-use-local":
            return cmd_dso_use_local(args.path)
        if args.command == "dso-check":
            return cmd_dso_check()
        return run_camera_action(args.command, yes=args.yes, clean=args.clean, expect=getattr(args, "expect", None))
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
