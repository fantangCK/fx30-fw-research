#!/usr/bin/env python3
"""FX30 camera tools and RAMFX package export."""

import argparse
import hashlib
import os
import sys
import webbrowser
from pathlib import Path

ROOT = Path(__file__).resolve().parent
TOOLS = ROOT / "tools"
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import fx30_tool as core
from fx30_i18n import translate


def clear_screen():
    if sys.stdout.isatty():
        os.system("cls" if os.name == "nt" else "clear")


def confirm_execution(action, notice):
    clear_screen()
    print(translate('注意'))
    print("-" * 64)
    print(translate(notice))
    print(translate("操作：") + action)
    answer = input(translate('输入 YES/Y（不区分大小写）确认执行，其他输入取消: ')).strip().lower()
    if answer not in ("yes", "y"):
        print(translate('已取消。'))
        input(translate('按回车返回。'))
        return False
    return True

ZADIG_PAGE = "https://zadig.akeo.ie/"


def download_zadig():
    webbrowser.open(ZADIG_PAGE)
    print(translate('已打开 Zadig 官方下载页。'))
    input(translate('\n按回车返回。'))


def uninstall_libusbk():
    if os.name != "nt":
        print(translate('\nlibusbK 卸载脚本只支持 Windows。'))
        input(translate('按回车返回。'))
        return
    script = ROOT / "tools" / "uninstall-libusbk.ps1"
    core.run([
        "powershell.exe",
        "-NoProfile",
        "-ExecutionPolicy",
        "Bypass",
        "-File",
        str(script),
        "-Execute",
        "-Force",
    ])
    input(translate('\n按回车返回。'))


FEATURE_ITEMS = [
    {
        "num": 1, "group": translate('OG 功能'), "subgroup": None,
        "command": "OG: apply",
        "description": translate('解锁：写入 4K open gate RAM 补丁。'),
        "notice": translate('高风险 RAM 写入。公开 kit 只支持 FX30 6.01；拔电池 10 秒恢复。执行前相机设为 XAVC S 4K 24p/25p，保持开机。'),
        "script": "fx30_open_gate.py", "args": ["apply", "--yes"],
    },
    {
        "num": 2, "group": translate('OG 功能'), "subgroup": None,
        "command": "OG: putback",
        "description": translate('恢复：撤销 open gate RAM 补丁。'),
        "notice": translate('写入 RAM 回滚值。执行过程中相机保持开机；拔电池 10 秒也可恢复 stock。'),
        "script": "fx30_open_gate.py", "args": ["putback", "--yes"],
    },
]

DEV_ITEMS = [
    {
        "num": 1,
        "command": "OG: plan",
        "description": translate('查看 open gate 实现方式、版本边界和安全步骤。'),
        "notice": translate('只显示流程和边界，不连接相机。'),
        "script": "fx30_open_gate.py", "args": ["plan"],
    },
    {
        "num": 2,
        "command": "OG: check",
        "description": translate('只读检查 open gate 内存补丁状态。'),
        "notice": translate('连接相机并读取状态。不写内存，不写 PDT，不写固件。'),
        "script": "fx30_open_gate.py", "args": ["check"],
    },
    {
        "num": 3,
        "command": "OG: dump",
        "description": translate('只读导出传感器、编码器和屏幕状态。'),
        "notice": translate('连接相机并读取状态。不写内存，不写 PDT，不写固件。'),
        "script": "fx30_open_gate.py", "args": ["dump"],
    },
    {
        "num": 4,
        "command": "OG: apply --dry-run",
        "description": translate('模拟 4K open gate 补丁流程，不写入相机。'),
        "notice": translate('本地模拟公开 kit 的步骤和 guard，不连接相机。'),
        "script": "fx30_open_gate.py", "args": ["apply", "--dry-run"],
    },
    {
        "num": 5,
        "command": "CL: plan",
        "description": translate('查看 Creative Look 内存捕获的区域和安全边界。'),
        "notice": translate('只显示捕获计划，不连接相机。'),
        "script": "fx30_cl_capture.py", "args": ["plan"],
    },
    {
        "num": 6,
        "command": "CL: capture",
        "description": translate('真机捕获 CL 内存参数（只读 helper，会话内自删）。'),
        "notice": translate('连接相机并部署只读捕获库。RAM-only：不写 flash，会话结束即删除。需要先装好 Zadig 驱动。'),
        "script": "fx30_cl_capture.py", "args": ["capture", "--go"],
        "prompt_firmware": True,
    },
    {
        "num": 7,
        "command": "CL: analyze",
        "description": translate('离线扫描捕获结果（U0D 矩阵链 / gamma 曲线）。'),
        "notice": translate('纯本地离线分析，不连接相机。需要输入会话目录。'),
        "script": "fx30_cl_capture.py", "args": ["analyze"],
        "prompt_session_dir": True,
    },
]


FEATURE_BY_ID = {str(item["num"]): item for item in FEATURE_ITEMS}
DEV_BY_ID = {str(item["num"]): item for item in DEV_ITEMS}


def execute(choice, table):
    item = table.get(choice)
    if item is None:
        print(translate('无效选择。'))
        input(translate('按回车继续。'))
        return
    action = f'{item["command"]} --- {translate(item["description"])}'
    args = list(item["args"])
    if item.get("prompt_firmware"):
        version = input(translate("输入相机菜单显示的固件版本（留空取消）：")).strip()
        if not version:
            return
        args.extend(["--firmware-shown", version])
    if item.get("prompt_session_dir"):
        print(translate('会话目录形如 reference/fx30-open-gate-test/windows/camera_private/CT6_***_fx30_clcap'))
        session_dir = input(translate('输入会话目录路径: ')).strip()
        if not session_dir:
            print(translate('已取消。'))
            input(translate('按回车返回。'))
            return
        args = args + [session_dir]
    if confirm_execution(action, item["notice"]):
        core.run_tool(item["script"], args)
        input(translate('\n按回车返回。'))


def print_feature_row(number, command, description):
    print(f" {number:2d}. {command:<36} --- {translate(description)}")


def feature_menu():
    while True:
        clear_screen()
        print("=" * 64)
        print(translate('功能解锁（RAM-only / 只读）'))
        print("=" * 64)
        print(translate('OG 支持临时解锁与恢复。测试和诊断入口位于开发选项。'))
        print(translate('提醒：RAM 补丁会写相机内存；拔电池 10 秒恢复；只在支持版本执行。'))
        print(translate('主菜单第 6 项提供持久化工具。'))
        print("-" * 64)

        for item in FEATURE_ITEMS:
            print_feature_row(item["num"], item["command"], item["description"])

        print(translate('  0. 返回'))

        choice = input(translate('输入数字: ')).strip()
        if choice == "0":
            return
        execute(choice, FEATURE_BY_ID)


def dev_menu():
    while True:
        clear_screen()
        print("=" * 64)
        print(translate('开发选项（仅做开发使用）'))
        print("=" * 64)
        print(translate('警告：本菜单是逆向工程的测试/诊断语句，不是用户功能。'))
        print(translate('输出仅供开发分析；除非你知道自己在做什么，否则不要使用。'))
        print("-" * 64)

        for item in DEV_ITEMS:
            print_feature_row(item["num"], item["command"], item["description"])

        print(translate('  0. 返回'))

        choice = input(translate('输入数字: ')).strip()
        if choice == "0":
            return
        execute(choice, DEV_BY_ID)


def menu():
    while True:
        clear_screen()
        print("=" * 64)
        print(translate('FX30（RAM-only / 可逆）'))
        print("=" * 64)
        print(translate('  1. 下载 Zadig'))
        print(translate('  2. 检查环境'))
        print(translate('  3. 功能解锁'))
        print(translate('  4. 开发选项（仅做开发使用）'))
        print(translate('  5. 卸载 libusbK'))
        print(translate('  6. 切换到 Flash（持久化工具）'))
        print('  7. Language / 语言')
        print(translate('  0. 关闭'))
        print("-" * 64)

        choice = input(translate('输入数字: ')).strip()
        if choice == "1":
            if confirm_execution(translate('下载 Zadig'), translate('打开 Zadig 官方下载页。请在浏览器里自行下载。')):
                download_zadig()
        elif choice == "2":
            if confirm_execution(translate('检查环境'), translate('检查本机 Python、PMCA、USB 环境和相机连接状态。')):
                core.run_env_check()
                input(translate('\n按回车返回。'))
        elif choice == "3":
            feature_menu()
        elif choice == "4":
            dev_menu()
        elif choice == "5":
            if confirm_execution(translate('卸载 libusbK'), translate('需要管理员 PowerShell。脚本会删除检测到的 libusbK 驱动包。')):
                uninstall_libusbk()
        elif choice == "6":
            flash_menu()
        elif choice == "7":
            language_menu()
        elif choice == "0":
            return 0
        else:
            print(translate('无效选择。'))
            input(translate('按回车继续。'))


FLASH_ITEMS = [
    {
        "num": 1, "group": 'PDT 注入', "subgroup": None,
        "command": "PDT: inspect-probe",
        "description": '查看相机 PDT 设置状态和已知功能开关。',
        "notice": '连接相机并读取 PDT。不写 PDT。',
        "script": "pdt_inspect.py", "args": ["probe"],
    },
    {
        "num": 2, "group": 'PDT 注入', "subgroup": None,
        "command": "PDT: restore",
        "description": '恢复之前保存的相机设置快照。',
        "notice": '写入完整快照。执行前会保存当前状态。',
        "script": "pdt_lossless_raw.py", "args": ["restore"],
    },
    {
        "num": 3, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: probe",
        "description": '查看当前拍摄驱动模式。',
        "notice": '连接相机并读取当前状态。不写 PDT。',
        "script": "fx30_burst_write.py", "args": ["probe"],
    },
    {
        "num": 4, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: burst --dry-run",
        "description": '预览开启隐藏连拍的结果，不会修改相机。',
        "notice": '连接相机并计算差异。不写 PDT。',
        "script": "fx30_burst_write.py", "args": ["burst", "--dry-run"],
    },
    {
        "num": 5, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: burst",
        "description": '开启隐藏连拍。',
        "notice": '写入 PDT。执行前会自动保存完整快照。',
        "script": "fx30_burst_write.py", "args": ["burst", "--yes"],
    },
    {
        "num": 6, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: single",
        "description": '关闭隐藏连拍，恢复单张拍摄。',
        "notice": '写入 PDT 回滚值。执行前会自动保存完整快照。',
        "script": "fx30_burst_write.py", "args": ["single", "--yes"],
    },
    {
        "num": 7, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: timer2 --dry-run",
        "description": '预览 2 秒自拍定时，不会修改相机。',
        "notice": '连接相机并计算差异。不写 PDT。',
        "script": "fx30_burst_write.py", "args": ["timer2", "--dry-run"],
    },
    {
        "num": 8, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: timer2",
        "description": '开启 2 秒自拍定时。',
        "notice": '写入 PDT。执行前会自动保存完整快照。',
        "script": "fx30_burst_write.py", "args": ["timer2", "--yes"],
    },
    {
        "num": 9, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: speed-priority --dry-run",
        "description": '预览速度优先连拍，不会修改相机。',
        "notice": '连接相机并计算差异。不写 PDT。该模式是未验证实验项。',
        "script": "fx30_burst_write.py", "args": ["speed-priority", "--dry-run", "--experimental"],
    },
    {
        "num": 10, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: speed-priority",
        "description": '开启速度优先连拍。',
        "notice": '写入 PDT。执行前会自动保存完整快照。该模式是未验证实验项。',
        "script": "fx30_burst_write.py", "args": ["speed-priority", "--yes", "--experimental"],
    },
    {
        "num": 11, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: raw-burst --dry-run",
        "description": '预览 RAW 连拍，不会修改相机。',
        "notice": '连接相机并计算差异。不写 PDT。该模式是未验证实验项。',
        "script": "fx30_burst_write.py", "args": ["raw-burst", "--dry-run", "--experimental"],
    },
    {
        "num": 12, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: raw-burst",
        "description": '开启 RAW 连拍。',
        "notice": '写入 PDT。执行前会自动保存完整快照。该模式是未验证实验项。',
        "script": "fx30_burst_write.py", "args": ["raw-burst", "--yes", "--experimental"],
    },
    {
        "num": 13, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: burst-self2 --dry-run",
        "description": '预览 2 秒连续自拍，不会修改相机。',
        "notice": '连接相机并计算差异。不写 PDT。该模式是未验证实验项。',
        "script": "fx30_burst_write.py", "args": ["burst-self2", "--dry-run", "--experimental"],
    },
    {
        "num": 14, "group": 'PDT 注入', "subgroup": '连拍菜单',
        "command": "BURST: burst-self2",
        "description": '开启 2 秒连续自拍。',
        "notice": '写入 PDT。执行前会自动保存完整快照。该模式是未验证实验项。',
        "script": "fx30_burst_write.py", "args": ["burst-self2", "--yes", "--experimental"],
    },
    {
        "num": 15, "group": 'PDT 注入', "subgroup": 'RAW 无损压缩（oracle 测定）',
        "command": "RAW: probe",
        "description": '查看当前 RAW 压缩类型（singleton 0x913a2）。',
        "notice": '连接相机并读取当前状态。不写 PDT。',
        "script": "pdt_lossless_raw.py", "args": ["probe"],
    },
    {
        "num": 16, "group": 'PDT 注入', "subgroup": 'RAW 无损压缩（oracle 测定）',
        "command": "RAW: write-lossless --dry-run",
        "description": '预览写入无损压缩，不会修改相机。',
        "notice": '连接相机并计算差异。不写 PDT。oracle 测定写入集=单字节 0x913a2。',
        "script": "pdt_lossless_raw.py", "args": ["write-lossless", "--dry-run"],
    },
    {
        "num": 17, "group": 'PDT 注入', "subgroup": 'RAW 无损压缩（oracle 测定）',
        "command": "RAW: write-lossless",
        "description": '写入无损压缩 RAW（QEMU oracle 测定的原厂写入集）。',
        "notice": '写入 PDT 单字节 0x913a2: 05->01。执行前自动保存完整快照。写后冷启动，拍一张 RAW 用 exiftool 验证编码。',
        "script": "pdt_lossless_raw.py", "args": ["write-lossless", "--yes"],
    },
    {
        "num": 18, "group": 'PDT 注入', "subgroup": 'RAW 无损压缩（oracle 测定）',
        "command": "RAW: write-uncompressed --dry-run",
        "description": '预览写入无压缩 RAW，不会修改相机。',
        "notice": '连接相机并计算差异。不写 PDT。实验项：oracle 未测定,值取自同一解码表。',
        "script": "pdt_lossless_raw.py", "args": ["write-uncompressed", "--dry-run"],
    },
    {
        "num": 19, "group": 'PDT 注入', "subgroup": 'RAW 无损压缩（oracle 测定）',
        "command": "RAW: write-uncompressed",
        "description": '写入无压缩 RAW（实验项,实机待验证）。',
        "notice": '写入 PDT 单字节 0x913a2: ->00。执行前自动保存完整快照。写后冷启动并拍 RAW 验证。',
        "script": "pdt_lossless_raw.py", "args": ["write-uncompressed", "--yes"],
    },
    {
        "num": 20, "group": 'PDT 注入', "subgroup": 'RAW 无损压缩（oracle 测定）',
        "command": "RAW: write-compressed",
        "description": '恢复默认压缩 RAW。',
        "notice": '写入 PDT 回滚值 01->05。执行前会自动保存完整快照。',
        "script": "pdt_lossless_raw.py", "args": ["write-compressed", "--yes"],
    },
    {
        "num": 21, "group": '固件注入', "subgroup": '高风险实验',
        "command": "FW-MENU: burst-menu-plan",
        "description": '查看连拍菜单显隐注入流程。',
        "notice": '只显示流程和边界，不修改相机。',
        "script": "firmware_menu_patch.py", "args": ["plan"],
    },
    {
        "num": 22, "group": '固件注入', "subgroup": '高风险实验',
        "command": "FW-MENU: burst-menu-patch",
        "description": '离线生成连拍菜单补丁版 appFw.so。',
        "notice": '只修改本地 appFw.so 副本，不写入相机。完整相机注入链路尚未开放。',
        "script": "firmware_menu_patch.py", "args": ["patch"],
    },
    {
        "num": 23, "group": '固件注入', "subgroup": '高风险实验',
        "command": "FW-MENU: raw-menu-plan",
        "description": '查看 RAW 设置菜单显隐研究状态。',
        "notice": '只显示研究状态和边界，不修改相机。',
        "script": "firmware_menu_patch.py", "args": ["raw-plan"],
    },
    {
        "num": 24, "group": 'OG 功能', "subgroup": None,
        "command": "OG: plan",
        "description": '查看 open gate 实现方式、版本边界和安全步骤。',
        "notice": '只显示流程和边界，不连接相机。',
        "script": "fx30_open_gate.py", "args": ["plan"],
    },
    {
        "num": 25, "group": 'OG 功能', "subgroup": None,
        "command": "OG: check",
        "description": '只读检查 open gate 内存补丁状态。',
        "notice": '连接相机并读取状态。不写内存，不写 PDT，不写固件。',
        "script": "fx30_open_gate.py", "args": ["check"],
    },
    {
        "num": 26, "group": 'OG 功能', "subgroup": None,
        "command": "OG: dump",
        "description": '只读导出传感器、编码器和屏幕状态。',
        "notice": '连接相机并读取状态。不写内存，不写 PDT，不写固件。',
        "script": "fx30_open_gate.py", "args": ["dump"],
    },
    {
        "num": 27, "group": 'OG 功能', "subgroup": None,
        "command": "OG: apply --dry-run",
        "description": '模拟 4K open gate 补丁流程，不写入相机。',
        "notice": '本地模拟公开 kit 的步骤和 guard，不连接相机。',
        "script": "fx30_open_gate.py", "args": ["apply", "--dry-run"],
    },
    {
        "num": 28, "group": 'OG 功能', "subgroup": None,
        "command": "OG: apply",
        "description": '写入 4K open gate RAM 补丁。',
        "notice": '高风险 RAM 写入。公开 kit 只支持 FX30 6.01；拔电池 10 秒恢复。执行前相机设为 XAVC S 4K 24p/25p，保持开机。',
        "script": "fx30_open_gate.py", "args": ["apply", "--yes"],
    },
    {
        "num": 29, "group": 'OG 功能', "subgroup": None,
        "command": "OG: putback",
        "description": '撤销 open gate RAM 补丁。',
        "notice": '写入 RAM 回滚值。执行过程中相机保持开机；拔电池 10 秒也可恢复 stock。',
        "script": "fx30_open_gate.py", "args": ["putback", "--yes"],
    },
]

FLASH_BY_ID = {str(item["num"]): item for item in FLASH_ITEMS}


PILOT_ITEMS = [
    {
        "num": 1,
        "command": "PILOT: plan",
        "description": '查看 SD 卡部署流程和验证边界。',
        "notice": '只显示流程，不连接相机，不写 SD 卡或固件。',
        "args": ["plan"],
    },
    {
        "num": 2,
        "command": "PILOT: doctor",
        "description": '检查本地 Pilot 工具和 FX30 参考映射。',
        "notice": '只检查本地文件，不连接相机。',
        "args": ["doctor"],
    },
    {
        "num": 3,
        "command": "PILOT: sd-list",
        "description": '读取 SD 卡 /pilot/modules.json 模块列表。',
        "notice": '只读取 SD 卡，不修改 SD 卡或相机。SD 卡建议使用 exFAT。',
        "args": ["sd-list"],
        "card": True,
    },
    {
        "num": 4,
        "command": "PILOT: sd-deploy",
        "description": '校验并部署指定的兼容 Pilot 模块。',
        "notice": '写入所选 SD 卡的 /pilot 目录并更新 modules.json；备份已有同名模块及清单。不安装 Pilot 框架。',
        "args": ["sd-deploy"],
        "card": True,
    },
    {
        "num": 5,
        "command": "PILOT: sd-logs",
        "description": '导出 SD 卡上的 Pilot 日志。',
        "notice": '只读取 SD 卡日志并保存到本地 pilot/local。',
        "args": ["sd-logs"],
        "card": True,
    },
    {
        "num": 6,
        "command": "PILOT: fw-check",
        "description": '核对本地 appFw.so 的大小与 SHA-256。',
        "notice": '只读本地文件。参考映射版本标为 unknown，哈希命中不代表真机兼容。',
        "args": ["fw-check"],
    },
    {
        "num": 7,
        "command": "PILOT: still-read",
        "description": '从 FX30 PDT 快照读取 RAW 压缩与连拍模式。',
        "notice": '只读取本地 FX30 快照。识别到设置值不代表已经验证出片或连拍速度。',
        "args": ["still-read"],
    },
]

PILOT_BY_ID = {str(item["num"]): item for item in PILOT_ITEMS}


def prompt_path(prompt):
    return input(prompt).strip().strip('"')


def prompt_card_root():
    answer = prompt_path(translate('输入 SD 卡根路径（例如 F:\\，留空取消）: '))
    if len(answer) == 2 and answer[1] == ":":
        answer += "\\"
    return answer


def execute_pilot(choice):
    item = PILOT_BY_ID.get(choice)
    if item is None:
        print(translate('无效选择。'))
        input(translate('按回车继续。'))
        return

    args = list(item["args"])
    notice = translate(item["notice"])
    if item.get("card"):
        card = prompt_card_root()
        if not card:
            return
        args.extend(["--card", card])
        notice += f"{translate('\n目标 SD 卡：')}{card}"
    if args[0] == "sd-deploy":
        module = prompt_path(translate('输入兼容的 Pilot .so 路径（留空取消）: '))
        if not module:
            return
        digest = input(translate('输入来自可信来源的模块 SHA-256: ')).strip()
        args.extend([module, "--sha256", digest])
        if core.run_pilot([*args, "--dry-run"]) != 0:
            input(translate('\n按回车返回。'))
            return
        notice += f"{translate('\n模块：')}{module}\nSHA-256: {digest}"
        args.append("--yes")
    elif args[0] == "fw-check":
        image = prompt_path(translate('输入本地 appFw.so 路径（留空取消）: '))
        if not image:
            return
        args.append(image)
    elif args[0] == "still-read":
        snapshot = prompt_path(translate('输入本地 FX30 PDT 快照路径（留空取消）: '))
        if not snapshot:
            return
        args.append(snapshot)

    action = f'{item["command"]} --- {translate(item["description"])}'
    if confirm_execution(action, notice):
        core.run_pilot(args)
        input(translate('\n按回车返回。'))


def pilot_menu():
    while True:
        clear_screen()
        print("=" * 64)
        print(translate('Pilot SD 卡 / 离线固件检查'))
        print("=" * 64)
        print(translate('SD 部署需要相机已安装兼容的 Pilot 框架。不连接 USB，不写固件。'))
        print("-" * 64)
        for item in PILOT_ITEMS:
            print_feature_row(item["num"], item["command"], item["description"])
        print(translate('  0. 返回'))

        choice = input(translate('输入数字: ')).strip()
        if choice == "0":
            return
        execute_pilot(choice)


def execute_flash(choice):
    if choice == "2":
        snapshot = core.choose_snapshot()
        if snapshot is None:
            input(translate('按回车返回。'))
            return
        item = FLASH_BY_ID[choice]
        action = f'{item["command"]} --- {translate(item["description"])}'
        notice = f"{translate('写入完整快照：')}{snapshot}{translate('。执行前会保存当前状态。')}"
        if confirm_execution(action, notice):
            core.run_tool(item["script"], ["restore", str(snapshot), "--yes"])
            input(translate('\n按回车返回。'))
        return

    item = FLASH_BY_ID.get(choice)
    if item is None:
        print(translate('无效选择。'))
        input(translate('按回车继续。'))
        return
    action = f'{item["command"]} --- {translate(item["description"])}'
    if confirm_execution(action, item["notice"]):
        if choice == "22":
            source = input(translate('输入原始 appFw.so 路径: ')).strip()
            output = input(translate('输入补丁版输出路径: ')).strip()
            if source and output:
                core.run_tool(item["script"], ["patch", source, output, "--force"])
        else:
            core.run_tool(item["script"], item["args"])
        input(translate('\n按回车返回。'))


def flash_feature_menu():
    while True:
        clear_screen()
        print("=" * 64)
        print(translate('持久化修改（PDT / 固件补丁）'))
        print("=" * 64)
        print(translate('提醒：本菜单的写入不会因拔电池恢复；快照保存在 dumps/。'))
        print("-" * 64)

        current_group = None
        current_subgroup = None
        for item in FLASH_ITEMS:
            if item["group"] != current_group:
                if current_group is not None:
                    print("-" * 64)
                print(translate(item["group"]))
                if item["group"] == "固件注入":
                    print(translate('提醒：谨慎使用。写入前会自动保存快照；实验模式每次只测一个。'))
                current_group = item["group"]
                current_subgroup = None
            if item["subgroup"] != current_subgroup:
                if item["subgroup"] is not None:
                    print(translate(item["subgroup"]))
                current_subgroup = item["subgroup"]
            print_feature_row(item["num"], item["command"], item["description"])

        print(translate('  0. 返回'))

        choice = input(translate('输入数字: ')).strip()
        if choice == "0":
            return
        execute_flash(choice)


def raw_timing_prompt():
    print(translate('  1. 平均暗纹间距'))
    print(translate('  2. 暗纹数量和首末中心行号'))
    print(translate('  3. 仅全图暗纹总数（粗估）'))
    print(translate('  0. 返回'))
    method = input(translate('输入数字: ')).strip()
    if method == "0":
        return
    fields = {
        "1": [("--spacing", '平均暗纹间距（原始图像行）: ')],
        "2": [
            ("--count", '同相暗纹数（含首尾）: '),
            ("--first-row", '第一条暗纹中心行号（从 0 起）: '),
            ("--last-row", '最后一条暗纹中心行号（从 0 起）: '),
        ],
        "3": [("--count", '同相暗纹数（含首尾）: ')],
    }
    if method not in fields:
        print(translate('无效选择。'))
        input(translate('按回车返回。'))
        return
    args = []
    for option, prompt in [
        ("--hz", '测试所用调光频率（Hz）: '),
        ("--height", '原始 Bayer 图像高度（行）: '),
        *fields[method],
    ]:
        value = input(translate(prompt)).strip()
        if not value:
            print(translate('已取消。'))
            return
        args.extend([option, value])
    core.run_tool("arw/pwm_timing.py", args)
    input(translate('\n按回车返回。'))


def raw_combination_test():
    profiles = (
        ("Lossless", "0x01", "0xA000"),
        ("Lossless", "0x01", "0xA100"),
        ("Uncompressed", "0x00", "0xA000"),
        ("Uncompressed", "0x00", "0xA100"),
    )
    print(translate('联动测试准备。当前可执行 CP 离线预检。'))
    for number, (raw_format, _, mode) in enumerate(profiles, 1):
        print(f"  {number}. {raw_format} + {mode}")
    print(translate('  0. 返回'))
    choice = input(translate('输入数字: ')).strip()
    if choice not in ("1", "2", "3", "4"):
        return
    raw_format, pdt_value, mode = profiles[int(choice) - 1]
    print(f"RAW: {raw_format} (PDT 0x913A2 = {pdt_value}) | CP: {mode}")
    print(translate('真机联动待验证。先关联单拍模式请求、实际提交和 SLVS-EC 接收字长。'))
    print(translate('真机对照应保持同一 RAW 格式，比较原模式和候选模式。'))
    path = prompt_path(translate('输入本地 FX30 6.01 cpapp-b.bin 路径（留空返回）: '))
    if path:
        core.run_tool("fx30_cp_raw_mode.py", [mode, path])
        input(translate('\n按回车返回。'))


def raw_test_menu():
    pdt_choices = dict(zip("123456", map(str, range(15, 21))))
    cp_choices = {"8": "0xA000", "9": "0xA100"}
    while True:
        clear_screen()
        print(translate('RAW 对照测试（PDT 注入与时序换算）'))
        print(translate('第 1–6 项使用 PDT。写入项只保存 RAW 格式字段 0x913A2。'))
        print(translate('第 7 项换算实测暗纹。第 8–9 项在电脑上执行 CP 模式选择。'))
        for number, item_id in pdt_choices.items():
            item = FLASH_BY_ID[item_id]
            print_feature_row(int(number), item["command"], item["description"])
        print(translate('  7. 暗纹时序换算'))
        print(translate('  8. 0xA000 · CP RAM 离线实验'))
        print(translate('  9. 0xA100 · CP RAM 离线实验'))
        print(translate(' 10. RAW + CP 联动测试准备'))
        print(translate('  0. 返回'))
        choice = input(translate('输入数字: ')).strip()
        if choice == "0":
            return
        if choice == "7":
            raw_timing_prompt()
        elif choice == "10":
            raw_combination_test()
        elif choice in cp_choices:
            path = prompt_path(translate('输入本地 FX30 6.01 cpapp-b.bin 路径（留空返回）: '))
            if path:
                core.run_tool("fx30_cp_raw_mode.py", [cp_choices[choice], str(path)])
                input(translate('\n按回车返回。'))
        else:
            execute_flash(pdt_choices.get(choice))


def flash_menu():
    while True:
        clear_screen()
        print("=" * 64)
        print(translate('FX30 持久化修改（PDT / 固件 / Pilot）'))
        print("=" * 64)
        print(translate('警告：PDT 与固件写入会持久化，拔电池不会恢复。'))
        print(translate('主菜单提供可逆的内存操作。'))
        print("-" * 64)
        print(translate('  1. PDT 与固件补丁'))
        print(translate('  2. Pilot SD 卡与离线检查'))
        print(translate('  3. RAMFX 菜单补丁（预编译）'))
        print(translate('  4. RAW 对照测试（PDT 注入与时序换算）'))
        print(translate('  0. 返回'))

        choice = input(translate('输入数字: ')).strip()
        if choice == "1":
            flash_feature_menu()
        elif choice == "2":
            pilot_menu()
        elif choice == "3":
            ramfx_menu()
        elif choice == "4":
            raw_test_menu()
        elif choice == "0":
            return 0
        else:
            print(translate('无效选择。'))
            input(translate('按回车继续。'))


RAMFX_MODULE = ROOT / "ramfx" / "prebuilt" / "fx30-6.01" / "ramfx-menu.so"


def export_ramfx(output_dir):
    checksum = RAMFX_MODULE.with_suffix(".so.sha256")
    if not RAMFX_MODULE.is_file() or not checksum.is_file():
        raise FileNotFoundError(translate("缺少 FX30 6.01 的 RAMFX 预编译包。"))
    data = RAMFX_MODULE.read_bytes()
    actual = hashlib.sha256(data).hexdigest()
    if checksum.read_text(encoding="ascii").strip() != f"{actual}  {RAMFX_MODULE.name}":
        raise ValueError(translate("RAMFX 模块 SHA-256 校验失败。"))

    output_dir = output_dir.expanduser().resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    output = output_dir / RAMFX_MODULE.name
    try:
        with output.open("xb") as stream:
            stream.write(data)
    except FileExistsError:
        if output.read_bytes() != data:
            raise FileExistsError(translate("输出目录已有不同的 RAMFX 模块：") + str(output)) from None
    print(translate("预编译模块：") + str(output))
    print(f"SHA-256: {actual}")


def ramfx_menu():
    while True:
        print(translate("\nFX30 RAMFX（6.01）"))
        print(translate("  1. 校验并导出预编译菜单模块"))
        print("  2. OG: apply")
        print("  3. OG: putback")
        print("  4. HD OS: apply")
        print("  5. HD OS: putback")
        print(translate("  0. 返回"))
        choice = input(translate("输入数字：")).strip()
        if choice == "0":
            return
        if choice in ("2", "3"):
            execute("1" if choice == "2" else "2", FEATURE_BY_ID)
            continue
        if choice in ("4", "5"):
            version = input(translate("输入相机菜单显示的固件版本（留空取消）：")).strip()
            if version:
                core.run_tool("fx30_hd_os.py", [
                    "apply" if choice == "4" else "putback", "--firmware-shown", version,
                ])
                input(translate("按回车返回。"))
            continue
        if choice != "1":
            print(translate("无效选择。"))
            continue
        print(translate("导出到电脑。真机加载和成像验收仍待完成。"))
        output = input(translate("输入导出目录（留空取消）：")).strip()
        if output:
            try:
                export_ramfx(Path(output))
            except (OSError, ValueError) as exc:
                print(f"[FAIL] {exc}")


def language_menu():
    print("  1. 简体中文")
    print("  2. English")
    print(translate("  0. 返回"))
    choice = input(translate("输入数字: ")).strip()
    if choice in ("1", "2"):
        os.environ["FX30_LANG"] = "zh" if choice == "1" else "en"


def main():
    try:
        parser = argparse.ArgumentParser(description="FX30")
        parser.add_argument("--lang", choices=("zh", "en"), default=os.environ.get("FX30_LANG", "zh"),
                            help="界面语言 / interface language")
        commands = parser.add_subparsers(dest="command")
        export = commands.add_parser("export-ramfx", help="导出预编译 RAMFX / export prebuilt RAMFX")
        export.add_argument("output_dir", type=Path)
        args = parser.parse_args()
        os.environ["FX30_LANG"] = args.lang
        if args.command == "export-ramfx":
            export_ramfx(args.output_dir)
            return 0
        core.prepare(Path(__file__).resolve())
        return menu()
    except KeyboardInterrupt:
        print(translate('\n已退出。'))
        return 130
    except Exception as exc:
        print(f"[FAIL] {exc}", flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
