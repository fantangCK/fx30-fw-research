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

import fx30_parts
import fx30_tool as core
from fx30_i18n import translate

# --- Shared prompts and Windows USB setup ---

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


def driver_menu():
    import fx30_driver
    fx30_driver.menu()


def prompt_path(prompt):
    return input(prompt).strip().strip('"')


def prompt_card_root():
    answer = prompt_path(translate('输入 SD 卡根路径（例如 F:\\，留空取消）: '))
    if len(answer) == 2 and answer[1] == ":":
        answer += "\\"
    return answer


# --- RAM-only operations and developer tools ---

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


# --- Flash: PDT and firmware operations ---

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


# --- RAW format and timing tests ---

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


def raw_camera_test():
    """ADC14 A/B test: PDT raw-format byte (persistent) plus CP enum-table force (RAM-only,
    one-time USB helper). The CP writes are 0xa000 (ADC14 candidate) / 0xa100 (ADC12 control)
    into the stills-mode enum table, with a read-only probe and a converging restore."""
    adc14_phases = {"3": "probe", "4": "force-a000", "5": "force-a100", "6": "restore"}
    while True:
        clear_screen()
        print(translate('真机 ADC14 对照（PDT 注入/恢复 + CP 枚举表 0xa000/0xa100 写入）'))
        print(translate('顺序要点：PDT 是持久写入，先做并可冷启动；CP 强制仅 RAM，冷启动即失效，'))
        print(translate('必须在拍摄前最后一个 USB 会话写入，且拍摄前不得冷启动。'))
        print(translate('  1. PDT：写入 Lossless（0x913A2=01，持久）'))
        print(translate('  2. PDT：恢复 Compressed（0x913A2=05，持久）'))
        print(translate('  3. CP：probe 枚举表状态（只读）'))
        print(translate('  4. CP：强制 0xa000（ADC14 候选，RAM-only）'))
        print(translate('  5. CP：强制 0xa100（ADC12 对照，RAM-only）'))
        print(translate('  6. CP：恢复 stock（任意强制态收敛）'))
        print(translate('  7. 完整交互式 A/B 流程（probe→强制→拍摄→对照→恢复，推荐）'))
        print(translate('  8. 实拍暗纹时序换算（拍摄后测量工具）'))
        print(translate('  0. 返回'))
        choice = input(translate('输入数字: ')).strip()
        if choice == "0":
            return
        if choice in ("1", "2"):
            item = FLASH_BY_ID["17" if choice == "1" else "20"]
            if confirm_execution(item["command"], item["notice"]):
                core.run_tool(item["script"], item["args"])
                input(translate('按回车继续。'))
        elif choice in adc14_phases:
            notice = ('CP 枚举表写入通过一次性 USB helper 完成，带旧值守卫与写后读回；'
                      '仅改 RAM，冷启动可还原。仍属实验性写入。')
            if confirm_execution("fx30_adc14_test.py " + adc14_phases[choice], notice):
                core.run_tool("fx30_adc14_test.py", [adc14_phases[choice]])
                input(translate('按回车继续。'))
        elif choice == "7":
            notice = ('完整 A/B 流程会多次连接/断开 USB 并引导拍摄两组照片；'
                      '中途按提示操作，切勿在强制后冷启动。')
            if confirm_execution("fx30_adc14_test.py run", notice):
                core.run_tool("fx30_adc14_test.py", ["run"])
                input(translate('按回车继续。'))
        elif choice == "8":
            print(translate('冷启动后固定光源和曝光拍单张 RAW，并测量暗纹。'))
            if input(translate('输入 Y 继续换算，其他输入返回: ')).strip().lower() == "y":
                raw_timing_prompt()


def raw_combination_test():
    profiles = (
        (None, None, "0xA000"),
        (None, None, "0xA100"),
        ("Lossless", "0x01", "0xA000"),
        ("Lossless", "0x01", "0xA100"),
        ("Uncompressed", "0x00", "0xA000"),
        ("Uncompressed", "0x00", "0xA100"),
    )
    print(translate('CP 离线预检。可选单独模式或带 RAW 格式的对照组合。'))
    for number, (raw_format, _, mode) in enumerate(profiles, 1):
        label = f"{raw_format} + {mode}" if raw_format else mode
        print(f"  {number}. {label}")
    print(translate('  0. 返回'))
    choice = input(translate('输入数字: ')).strip()
    profile = {str(number): item for number, item in enumerate(profiles, 1)}.get(choice)
    if profile is None:
        return
    raw_format, pdt_value, mode = profile
    if raw_format:
        print(f"RAW: {raw_format} (PDT 0x913A2 = {pdt_value}) | CP: {mode}")
    path = prompt_path(translate('输入本地 FX30 6.01 cpapp-b.bin 路径（留空返回）: '))
    if path:
        core.run_tool("fx30_cp_raw_mode.py", [mode, path])
        input(translate('\n按回车返回。'))


def raw_pdt_format_menu(preview, write):
    print(translate('  1. 预览 PDT 差异'))
    print(translate('  2. 写入 RAW 格式'))
    print(translate('  0. 返回'))
    choice = input(translate('输入数字: ')).strip()
    if choice == "1":
        execute_flash(preview)
    elif choice == "2":
        execute_flash(write)


def raw_test_menu():
    formats = {"2": ("16", "17"), "3": ("18", "19")}
    pdt_actions = {"1": "15", "4": "20"}
    while True:
        clear_screen()
        print(translate('RAW 对照测试（PDT 注入与时序换算）'))
        print(translate('第 1–4 项使用 PDT。写入项只保存 RAW 格式字段 0x913A2。'))
        print(translate('  1. 读取当前 RAW 格式'))
        print(translate('  2. Lossless（预览 / 写入）'))
        print(translate('  3. Uncompressed（实验项，预览 / 写入）'))
        print(translate('  4. 恢复默认 Compressed'))
        print(translate('  5. 实拍暗纹时序换算'))
        print(translate('  6. 真机 RAW 写入与 ADC 时序测试'))
        print(translate('  7. CP 模式与 RAW 组合离线预检'))
        print(translate('  0. 返回'))
        choice = input(translate('输入数字: ')).strip()
        if choice == "0":
            return
        if choice == "5":
            raw_timing_prompt()
        elif choice == "6":
            raw_camera_test()
        elif choice == "7":
            raw_combination_test()
        elif choice in formats:
            raw_pdt_format_menu(*formats[choice])
        else:
            execute_flash(pdt_actions.get(choice))


# --- Pilot SD card tools ---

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


# --- Pilot framework flash injection and restore ---

PILOT_FLASH_ITEMS = [
    # num, command, description, notice, subcommand, connects_camera, writes
    {
        "num": 1, "group": '框架 DSO（离线 / 网络）', "subgroup": None,
        "command": "DSO: doctor",
        "description": '检查注入链环境：上游文件、DSO、驱动绑定（不连接相机）。',
        "notice": '纯离线自检，不连接相机，不写任何文件（除生成补全映射缓存）。',
        "sub": "doctor", "camera": False, "write": False,
    },
    {
        "num": 2, "group": '框架 DSO（离线 / 网络）', "subgroup": None,
        "command": "DSO: download",
        "description": '从 GitHub release 下载 pilot_fx30.so 并核对钉死 SHA-256。',
        "notice": '只访问网络下载框架 DSO；哈希与登记不符即拒绝。release 未发布前会失败，可改用 DSO: use-local。',
        "sub": "dso-download", "camera": False, "write": False,
    },
    {
        "num": 3, "group": '框架 DSO（离线 / 网络）', "subgroup": None,
        "command": "DSO: use-local",
        "description": '用本地重建件 pilot/binaries/real/pilot_fx30.so 就位。',
        "notice": '只读本地文件并复制到 pilot/local/flash/；校验 FX30 标记与已知哈希。开发者路径。',
        "sub": "dso-use-local", "camera": False, "write": False,
    },
    {
        "num": 4, "group": '框架 DSO（离线 / 网络）', "subgroup": None,
        "command": "DSO: check",
        "description": '查看已就位框架 DSO 的大小、哈希与 FX30 标记。',
        "notice": '纯离线检查。',
        "sub": "dso-check", "camera": False, "write": False,
    },
    {
        "num": 5, "group": 'AP 框架注入（相机须为 6.01）', "subgroup": '流程顺序：5→6→7→8',
        "command": "AP: prepare-ap",
        "description": '只读预检：读相机 appFw.so 四窗口字节，生成相机专属注入计划。',
        "notice": '连接相机（MSC 模式）只读，不写相机。需要 pilot_fx30.so 已就位。',
        "sub": "ap-prepare", "camera": True, "write": False,
    },
    {
        "num": 6, "group": 'AP 框架注入（相机须为 6.01）', "subgroup": None,
        "command": "AP: writer-check",
        "description": '只读：机内写入器自检（mode=check）。',
        "notice": '连接相机只读执行机内 flasher 自检，不写 /usr 或 flash。',
        "sub": "ap-writer-check", "camera": True, "write": False,
    },
    {
        "num": 7, "group": 'AP 框架注入（相机须为 6.01）', "subgroup": None,
        "command": "AP: check",
        "description": '只读：AP 与常驻 DSO 的当前哈希状态。',
        "notice": '连接相机只读（页缓存）。',
        "sub": "ap-check", "camera": True, "write": False,
    },
    {
        "num": 8, "group": 'AP 框架注入（相机须为 6.01）', "subgroup": None,
        "command": "AP: install",
        "description": '注入框架：appFw.so 四窗口补丁 + /usr/lib/pilot_fx30.so + 清 WBI2。',
        "notice": '写固件。自动备份原文件到 pilot/local/device-state/backups/。中断后重跑 install/restore 即可续作。成功后必须关机拔电池 ≥10 秒再开机。',
        "sub": "ap-install", "camera": True, "write": True,
    },
    {
        "num": 9, "group": 'AP 框架注入（相机须为 6.01）', "subgroup": None,
        "command": "AP: update-pilot",
        "description": '只原子替换常驻 /usr/lib/pilot_fx30.so，不动 appFw.so 与 WBI2。',
        "notice": '写固件（仅 DSO）。自动备份。',
        "sub": "ap-update-pilot", "camera": True, "write": True,
    },
    {
        "num": 10, "group": '还原', "subgroup": None,
        "command": "AP: restore",
        "description": '还原 appFw.so 四个原始窗口并清 WBI2。',
        "notice": '写固件。使用 prepare-ap 记录的原始字节；写后同样需冷启动。',
        "sub": "ap-restore", "camera": True, "write": True,
    },
    {
        "num": 11, "group": '还原', "subgroup": None,
        "command": "AP: full-uninstall",
        "description": '完全卸载：还原 AP + 清除 pilot 文件与 WBI 备份。',
        "notice": '写固件。先执行 restore 再 purge；两步之间失败可重跑。',
        "sub": "ap-full-uninstall", "camera": True, "write": True,
    },
    {
        "num": 12, "group": '还原', "subgroup": 'WBI 工具',
        "command": "WBI: clear",
        "description": '备份并清零 /dev/nflasha5 WBI2 头（512 字节）。',
        "notice": '写固件。仅在上游流程提示需要时使用。',
        "sub": "wbi-clear", "camera": True, "write": True,
    },
    {
        "num": 13, "group": '还原', "subgroup": 'WBI 工具',
        "command": "WBI: restore",
        "description": '设备 WBI2 头全零时回写备份。',
        "notice": '写固件。',
        "sub": "wbi-restore", "camera": True, "write": True,
    },
    {
        "num": 14, "group": 'CP UIPC v4（高风险）', "subgroup": None,
        "command": "CP: check",
        "description": '只读：cpapp-b.bin 镜像状态与 SHA-256。',
        "notice": '连接相机只读。',
        "sub": "cp-check", "camera": True, "write": False,
    },
    {
        "num": 15, "group": 'CP UIPC v4（高风险）', "subgroup": None,
        "command": "CP: writer-check",
        "description": '只读：CP 文件系统与 WBI 状态自检。',
        "notice": '连接相机只读；建议全新电源周期执行。',
        "sub": "cp-writer-check", "camera": True, "write": False,
    },
    {
        "num": 16, "group": 'CP UIPC v4（高风险）', "subgroup": '流程顺序：14→15→16',
        "command": "CP: install",
        "description": '写入 CP UIPC v4 hook + handler（opengate/adc14/looks 的 cp_mem 依赖）。',
        "notice": '高风险写固件：直改 cpapp-b.bin。自动保存整镜像备份到 pilot/local/device-state/cp-backups/。写入与读回期间绝不断电、拔线或操作相机。SD 卡不能绕过，恢复只能 CP: restore。',
        "sub": "cp-install", "camera": True, "write": True,
    },
    {
        "num": 17, "group": 'CP UIPC v4（高风险）', "subgroup": None,
        "command": "CP: restore",
        "description": '还原 stock cpapp-b.bin。',
        "notice": '写固件。使用 cp-install 保存的整镜像备份校验。',
        "sub": "cp-restore", "camera": True, "write": True,
    },
    {
        "num": 18, "group": 'CP UIPC v4（高风险）', "subgroup": '异常修复',
        "command": "CP: repair-restore",
        "description": 'mixed/corrupt 异常状态下的守卫式修复还原。',
        "notice": '写固件。仅在上游工具明确指示时使用；保持相机通电连接。',
        "sub": "cp-repair-restore", "camera": True, "write": True,
    },
]

PILOT_FLASH_BY_ID = {str(item["num"]): item for item in PILOT_FLASH_ITEMS}


def prompt_pilot_firmware():
    text = input(translate("输入相机菜单显示的固件版本（留空取消）：")).strip()
    if not text:
        return None
    value = "".join(text.lower().split())
    for prefix in ("ver.", "ver"):
        value = value.removeprefix(prefix)
    if value != "6.01":
        print(translate("已取消：Pilot 固件注入只支持 FX30 6.01。"))
        return None
    return "6.01"


def execute_pilot_flash(choice):
    item = PILOT_FLASH_BY_ID.get(choice)
    if item is None:
        print(translate('无效选择。'))
        input(translate('按回车继续。'))
        return
    args = [item["sub"]]
    if item.get("write"):
        args.append("--yes")
    if item.get("camera") and prompt_pilot_firmware() is None:
        return
    action = f'{item["command"]} --- {translate(item["description"])}'
    if confirm_execution(action, translate(item["notice"])):
        core.run_pilot_flash(args)
        input(translate('\n按回车返回。'))


def pilot_flash_menu():
    while True:
        clear_screen()
        print("=" * 64)
        print(translate('Pilot 框架固件注入 / 还原（AP / CP / WBI）'))
        print("=" * 64)
        print(translate('警告：本菜单写固件分区（AP/CP/WBI），拔电池不会自动恢复；所有写操作自动备份到 pilot/local/device-state/，并提供还原入口。'))
        print(translate('相机固件必须为 6.01。DSO 未就位时先完成「框架 DSO」组。日志只写 pilot/local/flash-logs/，与 ramfx 会话完全分开。'))
        print("-" * 64)

        current_group = None
        current_subgroup = None
        for item in PILOT_FLASH_ITEMS:
            if item["group"] != current_group:
                if current_group is not None:
                    print("-" * 64)
                print(translate(item["group"]))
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
        execute_pilot_flash(choice)


# --- RAMFX package and menu ---

FORMAL_RAMFX_PACKAGE = ROOT / "ramfx" / "release" / "fx30-6.01-ramfx-formal"
PREBUILT_RAMFX_PACKAGE = ROOT / "ramfx" / "prebuilt" / "fx30-6.01"
DEBUG_RAMFX_PACKAGE = ROOT / "ramfx" / "test" / "adc14-v94"


def selected_ramfx_package(debug=False, package=None):
    if package is not None:
        return Path(package)
    if debug:
        return DEBUG_RAMFX_PACKAGE
    # Prefer the local prebuilt package when present. This is the package
    # intended for fx30.py loading; formal remains a fallback for clean trees.
    return PREBUILT_RAMFX_PACKAGE if PREBUILT_RAMFX_PACKAGE.is_dir() else FORMAL_RAMFX_PACKAGE


def export_ramfx(output_dir):
    import shutil
    if load_ramfx_chunked(package=FORMAL_RAMFX_PACKAGE, dry_run=True):
        raise ValueError("RAMFX formal package verification failed")
    shutil.copytree(FORMAL_RAMFX_PACKAGE, output_dir)

def run_ramfx_chunked(action, package, firmware_shown, clear_results=()):
    if firmware_shown != "6.01":
        raise RuntimeError(translate("RAMFX 真机导入只支持相机菜单显示固件为 6.01 的 ILME-FX30。"))
    core.prepare(Path(__file__).resolve())
    args = [action, str(Path(package).expanduser().resolve()), "--go", "--firmware-shown", firmware_shown]
    for digest in clear_results or ():
        args.extend(["--clear-result", digest])
    rc = core.run_tool("fx30_chunked.py", args)
    if rc:
        raise RuntimeError(translate("RAMFX 服务会话失败，退出码：") + str(rc))
    return 0


def load_ramfx_chunked(package=None, dry_run=False, go=False, firmware_shown=None, clear_results=(), debug=False):
    package = selected_ramfx_package(debug=debug, package=package)
    if dry_run:
        core.prepare(Path(__file__).resolve())
        return core.run_tool("fx30_chunked.py", ["dry-run", str(package.expanduser().resolve())])
    if not go:
        raise RuntimeError(translate("真机加载需要显式 --go。未连接相机。"))
    return run_ramfx_chunked("load", package, firmware_shown, clear_results)


def remove_ramfx_chunked(package=None, go=False, firmware_shown=None, clear_results=(), debug=False):
    if not go:
        raise RuntimeError(translate("清理残留需要显式 --go。未连接相机。"))
    return run_ramfx_chunked("remove", selected_ramfx_package(package=package, debug=debug), firmware_shown, clear_results)


def normalized_ramfx_firmware(text):
    value = "".join(text.lower().split())
    for prefix in ("ver.", "ver"):
        value = value.removeprefix(prefix)
    return value


def prompt_ramfx_firmware():
    text = input(translate("输入相机菜单显示的固件版本（留空取消）：")).strip()
    if not text:
        return None
    if normalized_ramfx_firmware(text) != "6.01":
        print(translate("已取消：RAMFX 真机导入目前只支持 FX30 6.01。"))
        return None
    return "6.01"


def print_ramfx_service_boundary():
    print(translate("RAMFX 真机导入使用普通 USB 服务会话，不是启动项，也不是固件/PDT/BK4 修改。"))
    print(translate("载荷必须短暂写入服务分区 /tmp/jiritsu/libJit.so；同一会话会删除。严格零 flash 写入做不到。"))
    print(translate("菜单结构、hook 和 puremem 监视线程只存在于 im.elf 运行内存。"))
    print(translate("RAW/Burst/OG/OS 行被选中时会调用原厂 setter 或内存钩子；设置本身可能按原厂正常路径保存。"))
    print(translate("首轮只验证菜单入口和导航。每次只试一个设置项，记录原值并恢复。"))
    print(translate("如果 RAMFX 已经在相机菜单中，不要重复导入；冷启动后再重新执行。重复注入通常会被旧值保护拒绝。"))


def print_ramfx_post_load_steps():
    print(translate("导入完成后的验收顺序："))
    print(translate("  1. 在相机进入 Setup → Operation Customize，确认 RAMFX 入口出现。"))
    print(translate("  2. 先进入/退出/重进菜单，确认导航稳定，再考虑单个功能项。"))
    print(translate("  3. 拔电池 10 秒冷启动，确认 RAMFX 入口消失；暖启动/WBI 需单独对照。"))


def ramfx_service_menu():
    while True:
        clear_screen()
        print(translate("RAMFX 真机导入（USB 服务）"))
        print(translate("-------------------正式版分块导入-------------------"))
        print(translate("  1. RAMFX 分块包离线校验"))
        print(translate("  2. RAMFX 分块真机导入"))
        print(translate("----------------------清理残留----------------------"))
        print(translate("  3. 清理 RAMFX 分块残留"))
        print(translate("---------------------说明与工具---------------------"))
        print(translate("  8. 查看导入机制和安全边界"))
        print(translate("  9. Windows USB 驱动管理"))
        print("-" * 52)
        print(translate("  0. 返回"))
        choice = input(translate("输入数字：")).strip()
        if choice == "0":
            return
        package = FORMAL_RAMFX_PACKAGE
        build = "formal"
        if choice == "8":
            print_ramfx_service_boundary()
            input(translate("按回车返回。"))
        elif choice == "9":
            driver_menu()
        elif choice == "1":
            try:
                rc = load_ramfx_chunked(package=package, dry_run=True)
                if rc:
                    raise RuntimeError(translate("RAMFX 分块离线校验失败，退出码：") + str(rc))
            except (OSError, ValueError, RuntimeError) as exc:
                print(f"[FAIL] {exc}")
            input(translate("按回车返回。"))
        elif choice == "2":
            version = prompt_ramfx_firmware()
            if not version:
                continue
            if confirm_execution(
                f"RAMFX {build} chunked service load",
                translate('高风险 RAM 写入。先逐片写入、读回并校验，最后才写入小型触发库；同会话删除全部分片和触发库。正式包；debug 包仅用于诊断。')
            ):
                try:
                    load_ramfx_chunked(package=package, go=True, firmware_shown=version)
                    print_ramfx_post_load_steps()
                except (OSError, ValueError, RuntimeError) as exc:
                    print(f"[FAIL] {exc}")
                input(translate("按回车返回。"))
        elif choice == "3":
            version = prompt_ramfx_firmware()
            if not version:
                continue
            if confirm_execution(
                f"RAMFX {build} chunked leftover cleanup",
                translate('只删除中断会话留下的同一 RAMFX 分片和触发库。此操作不卸载已经安装的内存 hook；恢复菜单需冷启动或结束 im.elf。')
            ):
                try:
                    remove_ramfx_chunked(package=package, go=True, firmware_shown=version)
                    print(translate("残留清理流程完成。"))
                except (OSError, ValueError, RuntimeError) as exc:
                    print(f"[FAIL] {exc}")
                input(translate("按回车返回。"))
        else:
            print(translate("无效选择。"))
            input(translate("按回车返回。"))


# --- Top-level navigation and CLI ---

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
        print(translate('  3. Pilot 框架固件注入 / 还原（AP / CP / WBI）'))
        print(translate('  4. RAW 对照测试（PDT 注入与时序换算）'))
        print(translate('  0. 返回'))

        choice = input(translate('输入数字: ')).strip()
        if choice == "1":
            flash_feature_menu()
        elif choice == "2":
            pilot_menu()
        elif choice == "3":
            pilot_flash_menu()
        elif choice == "4":
            raw_test_menu()
        elif choice == "0":
            return 0
        else:
            print(translate('无效选择。'))
            input(translate('按回车继续。'))



def language_menu():
    print("  1. 简体中文")
    print("  2. English")
    print(translate("  0. 返回"))
    choice = input(translate("输入数字: ")).strip()
    if choice in ("1", "2"):
        os.environ["FX30_LANG"] = "zh" if choice == "1" else "en"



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
        print(translate('  5. Windows USB 驱动管理（安装 / 恢复）'))
        print(translate('  6. 切换到 Flash（持久化工具）'))
        print('  7. Language / 语言')
        print(translate('  8. RAMFX 真机菜单导入'))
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
            driver_menu()
        elif choice == "6":
            flash_menu()
        elif choice == "7":
            language_menu()
        elif choice == "8":
            ramfx_service_menu()
        elif choice == "0":
            return 0
        else:
            print(translate('无效选择。'))
            input(translate('按回车继续。'))



def main():
    try:
        parser = argparse.ArgumentParser(description="FX30")
        parser.add_argument("--lang", choices=("zh", "en"), default=os.environ.get("FX30_LANG", "zh"),
                            help="界面语言 / interface language")
        commands = parser.add_subparsers(dest="command")
        commands.add_parser("ramfx-menu", help="RAMFX 分块菜单 / RAMFX chunked menu")
        export = commands.add_parser("export-ramfx", help="导出 RAMFX 分块包 / export RAMFX chunked package")
        export.add_argument("output_dir", type=Path)
        chunked = commands.add_parser("load-ramfx-chunked", help="分块导入 RAMFX 包 / chunked RAMFX package loader")
        chunked.add_argument("package", nargs="?", type=Path, default=None)
        chunked.add_argument("--debug", action="store_true", help="使用诊断测试包 / use diagnosed debug package")
        chunked.add_argument("--dry-run", action="store_true", help="离线模拟完整分块流程 / simulate the full part flow offline")
        chunked.add_argument("--go", action="store_true", help="确认连接真机执行 / confirm a live camera run")
        chunked.add_argument("--firmware-shown", help="相机菜单显示的固件版本 / firmware version shown by the camera")
        chunked.add_argument("--clear-result", action="append", default=[], metavar="SHA256")
        chunk_remove = commands.add_parser("remove-ramfx-chunked", help="清理分块包服务残留 / clean up chunked package leftovers")
        chunk_remove.add_argument("package", nargs="?", type=Path, default=None)
        chunk_remove.add_argument("--debug", action="store_true", help="使用诊断测试包 / use diagnosed debug package")
        chunk_remove.add_argument("--go", action="store_true")
        chunk_remove.add_argument("--firmware-shown")
        driver = commands.add_parser("driver", help="Windows USB 驱动管理 / USB drivers")
        driver.add_argument("action", choices=("status", "install", "restore", "menu"))
        driver.add_argument("--pid", type=str.upper, choices=("0E0E", "0336"))
        args = parser.parse_args()
        os.environ["FX30_LANG"] = args.lang
        if args.command == "ramfx-menu":
            ramfx_service_menu()
            return 0
        if args.command == "driver":
            import fx30_driver
            if args.action == "menu":
                driver_menu()
            elif args.action == "status":
                fx30_driver.status()
            else:
                fx30_driver.change(args.action, args.pid)
            return 0
        if args.command == "export-ramfx":
            export_ramfx(args.output_dir)
            return 0
        if args.command == "load-ramfx-chunked":
            return load_ramfx_chunked(package=args.package, dry_run=args.dry_run, go=args.go,
                                      firmware_shown=args.firmware_shown, clear_results=args.clear_result, debug=args.debug)
        if args.command == "remove-ramfx-chunked":
            return remove_ramfx_chunked(package=args.package, go=args.go,
                                        firmware_shown=args.firmware_shown)
        core.prepare(Path(__file__).resolve())
        return menu()
    except KeyboardInterrupt:
        print(translate('\n已退出。'))
        return 130
    except Exception as exc:  # noqa: BLE001 - top-level CLI reports any tool failure uniformly
        print(f"[FAIL] {exc}", flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
