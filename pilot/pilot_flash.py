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
ACTIVE_PLAN = WORK / "active-plan.json"
LOCAL_DSO = PILOT_DIR / "binaries" / "real" / "pilot_fx30.so"

# The release artifact must be byte-identical to the reproducible local rebuild
# (pilot/binaries/build-real-fx30.py). Update both the URL tag and the hash when
# publishing a new framework build. FX30_PILOT_DSO_URL overrides the download
# URL for testing; the pinned hash is never overridden.
DSO_RELEASE_URL = (
    "https://github.com/fantangCK/fx30-fw-search/releases/download/"
    "pilot-fx30-v0.1.0/pilot_fx30.so"
)
DSO_RELEASE_SHA256 = "bd796fb4ea859c88ae7c38a6b8c5f2e827d726bad122364d37539e70c23783b1"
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
        "created_utc": datetime.now(timezone.utc).isoformat(timescale="seconds"),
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


def driver_warnings():
    """Return (errors, warnings) about the 054C:0336 service device binding.

    The upstream transport uses libusb-1.0: WinUSB and libusbK work, the legacy
    libusb-win32 (libusb0) driver breaks flashing with pipe errors. A camera
    that never entered service mode simply has no 0336 binding yet — warn, do
    not fail, because the flasher raises service mode mid-session.
    """
    errors, warnings = [], []
    if os.name != "nt":
        return errors, warnings
    try:
        import fx30_driver
        rows = fx30_driver.devices()
    except Exception as exc:
        warnings.append(f"驱动状态查询失败（{exc}）；如 flashing 早期报 Pipe error 请检查 0336 驱动")
        return errors, warnings
    service = [row for row in rows if row.pid == "0336"]
    for row in service:
        bound = (row.service or "").lower()
        if bound in ("libusb0", "libusb-win32", "libusbk0") or "libusb-win32" in row.inf:
            errors.append(
                "054C:0336 服务设备绑定了 libusb-win32（libusb0）——上游注入链会立即 Pipe error。"
                "请先用主菜单第 5 项驱动管理把 0336 换成 WinUSB 或 libusbK。")
    if not service:
        warnings.append(
            "未发现 054C:0336 服务设备绑定。首次切服务模式时 Windows 需要已装 WinUSB/libusbK 驱动，"
            "否则会话会在认证阶段失败。可用主菜单第 5 项提前安装。")
    return errors, warnings


def precheck(action):
    errors, warnings = driver_warnings()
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
    return rc


def run_camera_action(action, yes=False):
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
            print(f"[OK] 相机专属注入计划已生成并设为活动：{plan_dir}")
            print("下一步：ap-writer-check → ap-check → ap-install，每步独立会话。")
        elif (plan_dir / "patch.json").is_file():
            set_active_plan(plan_dir)
        return rc

    if action.startswith("cp-"):
        upstream_action = action  # cp-check / cp-writer-check / cp-install / cp-restore / cp-repair-restore
        args = ["--map", MAP_OUT, "--transport-root", TRANSPORT, "--state-dir", STATE]
        if action in WRITE_ACTIONS:
            args.append("--yes")
        return run_logged([sys.executable, str(PILOT_PY), "flash", upstream_action, *map(str, args)], action)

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
        ap_args.append("--yes")
    rc = run_logged([sys.executable, str(PILOT_PY), "flash", upstream_action, *map(str, ap_args)], action)
    if rc == 0 and action in ("ap-install", "ap-update-pilot"):
        print("[下一步] 关机 → 拔电池 ≥10 秒 → 装回开机（WBI 休眠快照不会自动刷新），然后验收 SD 卡模块。")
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
    errors, warnings = driver_warnings()
    for warning in warnings:
        print(f"[注意] {warning}")
    for error in errors:
        print(f"[FAIL] {error}")
    print(f"状态目录：{STATE}\n操作日志：{LOGS}")
    print("本工具所有主机侧状态都在 pilot/local/ 下；不写 ramfx 会话目录、dumps/ 或 reference/。")
    return 1 if errors else 0


def cmd_plan():
    print("""FX30 Pilot 框架注入 / 还原流程（固件写入，高风险）

准备（离线）：
  doctor            检查上游链、DSO、驱动绑定
  dso-download      从发布页下载 pilot_fx30.so（钉死 SHA-256）
  dso-use-local     或用 pilot/binaries/real/ 本地重建件（开发者）

AP 框架（每步独立 USB 会话，相机保持 MSC 模式连接）：
  ap-prepare        只读预检：读相机 AP 四窗口字节，生成相机专属计划（不写相机）
  ap-writer-check   只读：机内写入器自检（不写）
  ap-check          只读：AP / 常驻 DSO 哈希状态
  ap-install        写入：四窗口补丁 + /usr/lib/pilot_fx30.so + 清 WBI2（自动备份）
  ap-update-pilot   写入：只更新常驻 DSO（不动 appFw.so）

还原：
  ap-restore        还原 AP 四个原始窗口并清 WBI2
  ap-full-uninstall 还原 + 清除 pilot 文件，完全卸载
  wbi-clear         备份并清零 WBI2 头（512B）
  wbi-restore       设备头全零时回写 WBI2 头

CP UIPC v4（更高风险：直改 cpapp-b.bin，拔 SD 卡不能绕过）：
  cp-check          只读：CP 镜像状态与哈希
  cp-writer-check   只读：CP 文件系统与 WBI 状态
  cp-install        写入：UIPC v4 hook + handler（自动整镜像备份）
  cp-restore        还原 stock CP 镜像
  cp-repair-restore 异常状态（mixed/corrupt）下的守卫式修复还原

注入成功后必须：关机 → 拔电池 ≥10 秒 → 装回开机。断点续作：install/restore
中断后直接重跑同一命令即可（check 报 mixed 属正常中间态）。""")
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
        return run_camera_action(args.command, yes=args.yes)
    except (OSError, ValueError, KeyError, RuntimeError) as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
