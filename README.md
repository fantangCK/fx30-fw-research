# Sony FX30 固件研究与验证工具

[English](README.en.md) · [文档索引](docs/README.md) · [版本验收记录](docs/version-validation.md)

这套工具用来研究 Sony ILME-FX30 的菜单和拍摄设置。我们主要测试 6.00 和 6.01，涉及固定地址的 RAMFX 实验只适用于 **6.01**。

如果你想知道 FX30 能不能拍无损压缩 RAW，可以直接看[真机设置流程](docs/pdt.md)和 [ARW 样片验证方法](tools/arw/README.md)。如果你更关心某个选项为什么没出现在菜单里，可以先用 [QEMU](docs/qemu.md) 跑官方固件，整个过程无需连接相机。

## 已经验证了什么

| 功能 | 验证结果 | 如何恢复 |
|---|---|---|
| 无损压缩 RAW | 真机样片已验证。修改 PDT 即可，无需额外打菜单补丁 | `write-compressed` 或恢复原快照 |
| 隐藏连拍 | 真机已测试 `burst` 和 `single`。其他档位仍在实验中 | `single` 或恢复原快照 |
| 无压缩 RAW | 仍需用真机样片核验 | `write-compressed` 或恢复原快照 |
| RAW 菜单 | [15 字节补丁](docs/raw-menu-patch.md)已在 QEMU 中显示三种选项并可选中 | 恢复原始 appFw，真机部署前清理 WBI |
| Open Gate | [公开工具](docs/open-gate.md)支持 6.01 的 4K 模式 | 取出电池，等待 10 秒 |
| RAMFX | QEMU 已验证 RAW、连拍和风扇策略的设置回读 | 退出前改回原值，菜单随进程退出而消失 |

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

需要英文界面时，运行 `python fx30.py --lang en`，或在主菜单选 **7** 切换语言。主菜单 **5** 管理 USB 驱动，**6** 提供 PDT 读写、快照恢复和离线补丁工具。

- 主菜单 **8** 进入 RAMFX 真机导入。R7 分块包选 **1** 离线校验、**2** 真机导入。单文件包选 **3** 离线校验、**4** 真机导入、**5** 导出原模块和 `ramfx-parts/`（每片最多 60 KiB，含 SHA-256 清单）。清理残留时，分块包选 **6**，单文件包选 **7**。
- 用 `python fx30.py export-ramfx <输出目录>` 校验并导出 FX30 6.01 的预编译模块。用户端只需要 Python。

## 在 QEMU 里试用风扇菜单

按 [QEMU 部署指南](docs/qemu.md)准备好 WSL2 和 FX30 6.01 固件。然后从仓库根目录运行下面的命令，用当前源码冷启动。旧快照和旧预编译包不会自动获得新菜单。

```bash
bash ramfx/start.sh --native-menu --web
```

打开[本地控制台](http://127.0.0.1:8765/)，进入 **Setup → Operation Customize → RAMFX → System → Fan Control**。从 Auto 向下依次是 Minimum、Off in Rec 和 Always Off。星号表示相机软件当前读回的策略。

选择 **Always Off** 后，确认页默认停在 Cancel。关闭风扇可能导致机身过热。QEMU 能验证四档切换和取消操作，无法测量风扇转速，也无法验证真机散热效果。测试结束后请选回 Auto。详见[风扇测试记录](ramfx/evidence/fan-601.md)。

## 连接真机前

**PDT/BK4 写入会保留到下次开机。** 请先保存本机的完整快照，再运行 `probe` 和 `--dry-run`。核对固件版本、偏移、原值和目标值后，才执行带 `--yes` 的命令。每次只改一项，读回不一致时停止操作并检查备份。

只操作自己的设备。禁止使用 `0x4003 FORMAT` 和 `0x4006 FIRMUP`。离线补丁工具只生成文件。若要将修改后的固件部署到真机，必须保留原件、准备恢复方案并清理 WBI（Warm Boot Image），否则相机可能从旧快照恢复。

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

```bash
python tools/pdt_lossless_raw.py probe
python tools/pdt_lossless_raw.py write-lossless --dry-run
python tools/pdt_lossless_raw.py write-lossless --yes
# 恢复压缩 RAW 时再执行
python tools/pdt_lossless_raw.py write-compressed --yes
```

`write-lossless` 写入 `0x913a2 = 01`。写入后需要冷启动：拔 USB、取电池、等待至少 30 秒、装回电池再开机。随后拍摄一张 RAW，并用 ARW 工具确认实际编码：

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

## 代码与文档

- [主机工具](tools/)负责 USB 通信、PDT 快照、离线补丁和 ARW 验证。
- [QEMU 套件](qemu/)提供模拟器启动脚本、浏览器控制台和按键注入。
- [RAMFX](ramfx/README.md)负责原生菜单和 Creative Look 实验。[Pilot](pilot/)独立构建，负责 Pilot 模块、Open Gate 和超采样适配。两者不依赖对方的源码。

请自行准备合法取得的索尼固件。仓库不分发固件镜像、解包后的完整分区、机身专属数据或可直接刷写的修改版固件。个人快照请保存在本地 `dumps/` 目录。

## 参考项目

`reference/` 中的 submodule 只用于溯源和对照，不直接修改：

- `reference/fx30-senser-map`：FX30 服务通道、PDT、连拍和 Open Gate 实测资料
- `reference/fx30_fw`：FX30 6.01 固件解包和静态功能普查
- `reference/Sony-PMCA-RE`：Senser 认证、USB 协议和 backup 结构
- `reference/fx30-open-gate-test`：Open Gate RAM patch kit
- `reference/fx30-qemu`：FX30 QEMU 上游基础
- `reference/wildcard`：a6700 RAM 菜单与功能切换参考
- `reference/ZVE10-Plugin`：第一代 ZV-E10 的机背 LCD 实时校色，支持按亮度档独立调整 11 位显示曲线、原色对比和 S-Log 监看 LUT。校色仅作用于机背显示。 [校色源码](https://github.com/nolan2628/ZVE10-Plugin/blob/07512df60e9c1f2a5ef437fa505661b7800c5eef/src/zvp_color_cal.c)
