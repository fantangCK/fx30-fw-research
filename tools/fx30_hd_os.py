"""Run the reference FX30 6.01 HD oversampling steps through the USB kit."""

import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = ROOT / "reference" / "fx30-open-gate-test"
RUNNER = REFERENCE / "windows/tools/camera_tests/CT6_memory_read_check"
PAYLOADS = REFERENCE / "contrib/fx30-6.01-1080p-oversample"
STEPS = {
    "apply": ("L41", "3adae521e5e875d881496f76db3e49111094a14558e45517935a22dd8576a4ac"),
    "putback": ("L42", "4aeaab4ca0499a66df96799d9f2fbcf42c3c368e50f881eb0f9403c12a4b3651"),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=STEPS)
    parser.add_argument("--selftest", action="store_true")
    parser.add_argument("--firmware-shown", choices=("6.01",))
    args = parser.parse_args()
    if not args.selftest:
        if args.firmware_shown != "6.01":
            parser.error("输入相机菜单显示的 6.01 固件版本。")
        print("此操作会临时写入服务分区并在会话内清理，补丁修改 CP RAM。")
        print("应用前应冷启动至原厂传感器窗口，勿与 OG 或其他 CP 补丁叠加。")
        if input("确认已检查相机状态并同意临时写入服务分区，输入 YES：").strip() != "YES":
            return 1

    step, sha = STEPS[args.action]
    payload = PAYLOADS / f"libJit_fx30_{step}.so"
    if not (RUNNER / "fx30_run.py").is_file() or not payload.is_file():
        parser.error("缺少 FX30 参考 kit 或已编译的 HD OS 模块。")

    # Register the contributor's documented L41/L42 steps for this invocation.
    # The upstream checkout remains untouched and performs its own pin checks.
    sys.path.insert(0, str(RUNNER))
    import fx30_run as runner

    runner.WRITE_STEPS[step] = (str(payload), sha, f"{args.action} 1080p oversampling")
    runner.PINS[step] = (str(payload), sha)
    runner.LEVELS[step] = 200 + int(step[1:])
    flags = ["--selftest"] if args.selftest else ["--go", "--writes-memory", "--firmware-shown", "6.01"]
    sys.argv = [sys.argv[0], step, *flags]
    runner.main()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
