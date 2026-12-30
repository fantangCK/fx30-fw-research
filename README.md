# Sony FX30 固件研究与验证工具

[English](README.en.md) · [文档索引](docs/0-overview.md) · [版本验收记录](docs/14-version-validation.md)

本项目以 [GPL-3.0](LICENSE) 开源。

这套工具用来研究 Sony ILME-FX30 的菜单和拍摄设置。我们主要测试 6.00 和 6.01，涉及固定地址的 RAMFX 实验只适用于 **6.01**。

如果你想知道 FX30 能不能拍无损压缩 RAW，可以直接看[真机设置流程](docs/3-pdt.md)和 [ARW 样片验证方法](tools/arw/README.md)。如果你更关心某个选项为什么没出现在菜单里，可以先用 [QEMU](docs/5-qemu.md) 跑官方固件，整个过程无需连接相机。

## 已经验证了什么

| 功能 | 验证结果 | 如何恢复 |
|---|---|---|
| 无损压缩 RAW | 真机样片已验证（PDT 写入路径已退役，现由 RAMFX/Pilot 承担） | 恢复原快照；RAW 设置走 RAMFX/Pilot |
| 隐藏连拍 | 真机已测试 `burst` 和 `single`。其他档位仍在实验中 | `single` 或恢复原快照 |
| 无压缩 RAW | 仍需用真机样片核验（实验项） | 恢复原快照 |
| ~~RAW 菜单~~ | 15 字节补丁仅 QEMU 验证，已退役：不含 ADC14 联动 | — |
| Open Gate | [公开工具](docs/2-open-gate.md)支持 6.01 的 4K 模式 | 取出电池，等待 10 秒 |
| RAMFX | QEMU 已验证 RAW、连拍和风扇策略的设置回读 | 退出前改回原值，菜单随进程退出而消失 |
| Pilot RAW↔ADC14 | raw 模块真机已确认：RAW 文件类型联动 ADC14 selector | 模块内切回 Stock 或卸载模块 |

各功能的证据等级与验收边界统一记录在 [已验证内容索引](docs/13-tested-content-index.md)。

## 项目结构

```text
tools/        主机侧工具：USB 通信、PDT 快照、离线补丁、ARW 验证（索引见 tools/README.md）
qemu/         QEMU 全系统模拟增强套件（kit/ 交互工具、start.sh、fx30-start.bat）
ramfx/        RAMFX 原生菜单 + Creative Look 滤镜线（QEMU 验证 + 真机 MSC 分块部署）
pilot/        Pilot 框架适配线：上游 submodule、真机框架注入/还原、FX30 模块包
docs/         研究文档，按编号排序；0-overview.md 是总索引
reference/    只读参考 submodules（用途与许可见文末鸣谢）
dumps/        本机固件 dump 与快照（不入库）
```

`ramfx/` 与 `pilot/` 是两条独立演进的线：ramfx 管 QEMU 原生菜单实验和 CL 滤镜，pilot 管 Pilot 框架适配、OG/超采和运行时模块；两边不共享构建入口，互不把对方源码当实现依赖。

## Pilot 线简介

Pilot 是索尼相机的模块化运行时补丁框架（AP/CP 内存读写 + SD 卡模块加载）。本仓库的 pilot 线在上游基础上完成了 FX30 6.01 适配：

- **上游框架**：`pilot`（[fantangCK/Pilot:fx30-targets](https://github.com/fantangCK/Pilot/tree/fx30-targets)（上游 [Himpq/Pilot](https://github.com/Himpq/Pilot)），GPL-3.0 submodule）。FX30 的 AP 四窗口补丁图与 CP UIPC v4 补丁图已并入上游 `targets/fx30/`。
- **AP / CP / 框架 DSO**：统一以 `pilot` 锁定的 fantangCK/Pilot:fx30-targets 为准。AP writer 与 `pilot_fx30.so` 调用其构建脚本生成，CP writer 使用该提交自带的二进制。旧 fork 发布件仅供历史对照。见 [安装与完整性检查](docs/15-install-integrity.md)。
- **真机注入/还原**：`python pilot/pilot_flash.py`（也可从 `python fx30.py` 主菜单第 6 项进入向导）。AP 侧向 appFw.so 打四窗口 DT_INIT 挂钩、写入 `/usr/lib/pilot_fx30.so` 并清 WBI2；CP 侧按需直改 `cpapp-b.bin` 的 UIPC v4 hook。wrapper 在上游 flasher 之上增加了 FX30 身份核对、RAMFX/第三方字节检测、CP 写入顺序证据链和自动备份（状态都在 `pilot/local/`）。
- **SD 卡模块**：`pilot/modules/` 下的 FX30 模块包——raw（RAW↔ADC14）、burst、cardspeed、videomodel（Open Gate + 超采，含 5.7K 编码实验）、playback（OG 回放修复）、looks（Creative Look 引擎）、fan、checks、fwverify、menu_ui；另有默认关闭的 LAB 可选模块 monitor（OPD 监看）、precapture（预拍摄）、usb_storage / usbssd（USB-C 只读诊断）。构建与部署见 [pilot/FX30.md](pilot/FX30.md) 和 [sd.md](pilot/sd.md)。

完整移交状态、证据分级和红线见 [pilot/HANDOFF.md](pilot/HANDOFF.md)。

## 第一次运行

```bash
git clone --recurse-submodules https://github.com/fantangCK/fx30-fw-research.git
cd fx30-fw-research
python fx30.py
```

首次运行会创建 `.venv`、安装依赖并初始化 PMCA submodule。也可以只初始化环境：

```bash
python tools/fx30_tool.py --setup-only
python tools/fx30_tool.py --env
```

需要英文界面时，运行 `python fx30.py --lang en`，或在主菜单选 **7** 切换语言。主菜单 **5** 管理 USB 驱动，**6** 提供 PDT 读写、快照恢复、离线补丁、Pilot SD 卡工具和 Pilot 固件注入向导，**8** 导入 RAMFX 真机菜单包。

- 主菜单 **8** 使用 [RAMFX 正式分块包](ramfx/README.md)。选 **1** 离线校验、**2** 真机导入、**3** 清理匹配的分块残留。正式包默认；debug 包仅用于诊断。
- `python fx30.py export-ramfx <新目录>` 校验并导出完整分块包。

## 在 QEMU 里试用风扇菜单

按 [QEMU 部署指南](docs/5-qemu.md)准备好 WSL2 和 FX30 6.01 固件。然后从仓库根目录运行下面的命令，用当前源码冷启动。旧快照和旧预编译包不会自动获得新菜单。

```bash
bash ramfx/start.sh --native-menu --web
```

打开[本地控制台](http://127.0.0.1:8765/)，进入 **Setup → Operation Customize → RAMFX → System → Fan Control**。从 Auto 向下依次是 Minimum、Off in Rec 和 Always Off。星号表示相机软件当前读回的策略。

选择 **Always Off** 后，确认页默认停在 Cancel。关闭风扇可能导致机身过热。QEMU 能验证四档切换和取消操作，无法测量风扇转速，也无法验证真机散热效果。测试结束后请选回 Auto。风扇策略的验收边界见[已验证内容索引](docs/13-tested-content-index.md)。

## 连接真机前

**PDT/BK4 写入会保留到下次开机。** 请先保存本机的完整快照，再运行 `probe` 和 `--dry-run`。核对固件版本、偏移、原值和目标值后，才执行带 `--yes` 的命令。每次只改一项，读回不一致时停止操作并检查备份。

只操作自己的设备。禁止使用 `0x4003 FORMAT` 和 `0x4006 FIRMUP`。离线补丁工具只生成文件。若要将修改后的固件部署到真机，必须保留原件、准备恢复方案并清理 WBI（Warm Boot Image），否则相机可能从旧快照恢复。Pilot 固件注入/还原只走 `pilot/pilot_flash.py` 封装链，不要手工调用上游 flash 分区命令。

## Windows USB 驱动

双击 `FX30-USB.cmd` 可直接打开驱动管理。运行 `python fx30.py` 后，主菜单 **5**  可管理驱动。也可以直接运行 `python fx30.py driver menu`，无需管理员 PowerShell 或相机工具依赖。

- **1 安装当前模式**。只连接一台 FX30，停止文件传输。先使用海量存储模式 `054C:0E0E`。首次进入服务模式时，Windows 会识别出另一个设备 `054C:0336`。交互式 RAMFX 导入会在缺驱动时提示，只有确认后才会安装。
- **2 恢复海量存储**。先导出专用驱动，再请求 Windows 卸载对应设备的第三方驱动包。重插后应显示 `USBSTOR`。通常只需恢复这一项。
- **3 卸载服务驱动**。仅在不再使用服务功能时选择。该模式卸载后可能显示无驱动。卸载会保留电脑上的备份，不会移除相机中的 RAMFX。

程序按硬件 ID 匹配，无法仅凭 ID 证明具体型号。请确认没有其他同 ID 的设备。驱动更改会中断访问，按提示输入操作名和 PID，并批准 Windows UAC。程序拒绝共享包和无法确认归属的包，不强制删除。

安装优先使用 `%LOCALAPPDATA%\FX30\drivers` 中上次导出的专用包。没有备份时，可提供自行核实来源的 [libwdi](https://github.com/pbatard/libwdi) 命令行工具 `tools/wdi-simple.exe`（编译时需含 libusbK，或用 `FX30_WDI_SIMPLE` 指定完整路径）。普通 Zadig 图形程序不能改名替代。没有该工具时，首次可从主菜单 **1** 打开 Zadig 官网，在 Zadig 的 Options → List All Devices 中仅为上述两个模式分别选择 libusbK，之后重试。程序不会自行下载或运行未经确认的安装器。

```bat
python fx30.py driver status
python fx30.py driver install
python fx30.py driver restore --pid 0E0E
python fx30.py driver restore --pid 0336
```

## 常用命令

以下示例假设已激活 `.venv`。写入和恢复是两个独立操作，请按需执行单条命令。

### RAW 压缩类型

PDT RAW 格式写入已退役（不含 ADC14 联动）；RAW 文件类型与位深由 RAMFX/Pilot 承担。仍可只读查看当前 RAW 压缩类型：

```bash
python tools/pdt_lossless_raw.py probe
```

拍摄 RAW 后用 ARW 工具确认实际编码：

```bash
python tools/arw_check.py image.ARW
python tools/arw_check.py image.ARW --quick
```

默认全量解码需要先在 Windows 上运行 `tools/arw/build_arw_verify_tools.ps1`；`--quick` 只做 Python 抽样。细节见 [ARW 验证工具](tools/arw/README.md)。

### 隐藏连拍

```bash
python tools/fx30_burst_write.py probe
python tools/fx30_burst_write.py burst --dry-run
python tools/fx30_burst_write.py burst --yes
# 恢复单拍时再执行
python tools/fx30_burst_write.py single --yes
```

`burst` 和 `single` 会同时写入 `0x8EF80` 与 `0x91690`。其他 preset 属于实验项，需要显式加 `--experimental`，每次只测试一个。

### Open Gate

```bash
python tools/fx30_tool.py og plan
python tools/fx30_tool.py og apply --dry-run
python tools/fx30_tool.py og check --firmware 6.01
```

Open Gate 是 RAM patch，不写固件，不写 PDT。公开 kit 只开放 FX30 6.01 的 4K Open Gate；执行前按 `og plan` 检查相机状态。

### PDT 检查和快照

```bash
python tools/pdt_inspect.py probe
python tools/pdt_inspect.py check dumps/example.bin --features
python tools/pdt_inspect.py compare before.bin after.bin --gap 2
```

完整快照恢复优先于手写字节回滚：

```bash
python tools/pdt_lossless_raw.py restore dumps/pdt_before_YYYYMMDD_HHMMSS.bin --dry-run
python tools/pdt_lossless_raw.py restore dumps/pdt_before_YYYYMMDD_HHMMSS.bin --yes
```

### Pilot 框架

```bash
python pilot/pilot_flash.py plan        # 查看注入/还原流程
python pilot/pilot_flash.py dso-build   # WSL：从锁定的 upstream 构建 FX30 AP writer 和 DSO
python pilot/pilot_flash.py doctor      # 离线自检（不连相机）
```

真机操作使用主菜单 **6 → 3**，每步独立 USB 服务会话；不要跳过检查和冷启动。RAMFX 分块导入走 **8**，不依赖 Pilot。详见 [安装与完整性检查](docs/15-install-integrity.md)。

## 许可证

本项目原创部分以 [GPL-3.0](LICENSE) 发布。以下组件衍生自 GPL 上游，按其条款保留署名：

- `qemu/kit/astra_web_ui.html` 移植自 [ZVE10-Astra-Public](https://github.com/nolan2628/ZVE10-Astra-Public)（GPL-3.0），许可文本见 `qemu/kit/ASTRA-COPYING`。
- `qemu/cpemu/` 与 Open Gate 相关实现基于 Arcane Lantern 的 [fx30-open-gate-test](https://github.com/ArcaneLantern/fx30-open-gate-test)（GPL-3.0-only + NOTICE 附加条款），见 `qemu/cpemu/README.md`。
- `pilot/` 为 [fantangCK/Pilot:fx30-targets](https://github.com/fantangCK/Pilot/tree/fx30-targets)（上游 [Himpq/Pilot](https://github.com/Himpq/Pilot)）（GPL-3.0）submodule。

请自行准备合法取得的索尼固件。仓库不分发固件镜像、解包后的完整分区、机身专属数据或可直接刷写的修改版固件。个人快照请保存在本地 `dumps/` 目录。

## 鸣谢

`reference/` 中的 submodule 只用于溯源和对照，不直接修改。本项目的 QEMU、Pilot、OG 与真机工具链建立在以下工作之上：

| 项目 | 用途 | 许可 |
|---|---|---|
| [chocotan/fx30-qemu](https://github.com/chocotan/fx30-qemu) | QEMU 全系统模拟上游基础 | MIT |
| [ArcaneLantern/fx30-open-gate-test](https://github.com/ArcaneLantern/fx30-open-gate-test) | Open Gate RAM patch kit；本项目 OG 实现与 `qemu/cpemu` 基于其工作 | GPL-3.0-only（附加条款见其 NOTICE） |
| [fantangCK/Pilot:fx30-targets](https://github.com/fantangCK/Pilot/tree/fx30-targets)（上游 [Himpq/Pilot](https://github.com/Himpq/Pilot)） | Pilot 运行时框架、FX30 AP/CP 表、writer 与 DSO 源码 | GPL-3.0 |
| [ma1co/Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE) | Senser 认证、USB/Jiritsu 协议与 backup 结构 | MIT |
| [t2r05/fx30-senser-map](https://github.com/t2r05/fx30-senser-map) | FX30 服务通道、PDT、连拍与 Open Gate 实测资料 | 文档 CC BY-NC-SA 4.0，工具 MIT |
| [OlliV/fx30_fw](https://github.com/OlliV/fx30_fw) | FX30 6.01 固件解包与静态功能普查（仅作参考） | CC BY-NC-SA 4.0 |
| [Mehanna98/Project-Wildcard-a6700](https://github.com/Mehanna98/Project-Wildcard-a6700) | a6700 RAM 菜单与功能切换参考 | GPL-3.0 |
| [nolan2628/ZVE10-Astra-Public](https://github.com/nolan2628/ZVE10-Astra-Public) | QEMU 网页控制台界面移植来源 | GPL-3.0 |
| [nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) | ZV-E10 机背 LCD 实时校色参考 | GPL-3.0 |
| [Erlla/sony-a7m4-custom-firmware](https://github.com/Erlla/sony-a7m4-custom-firmware) | A7M4 自制固件研究参考 | GPL-3.0 |

索尼固件及相关二进制资源版权归 Sony Group Corporation 所有，本仓库不包含也不分发任何索尼固件镜像。
