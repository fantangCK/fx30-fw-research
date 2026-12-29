# FX30 版本交接与快速验收

基线日期为 2026-12-13。每次更新先记录 Git 提交、工作区是否有未提交改动、机型和显示的固件版本。真机与 QEMU 分别记录结果。下表的通过状态来自现有记录，升级后按受影响的功能重测。

## 1. 功能索引

| 功能 | 执行入口 | 已有证据 | 更新后核对 |
|---|---|---|---|
| 环境与双语 | `python fx30.py`，主菜单 2、7；`--lang en` | 双语菜单和子菜单跳转已验证 | 入口、确认、取消、返回；子工具日志可能使用自身语言 |
| RAMFX 预编译包 | 主菜单 8 → 1；`python fx30.py export-ramfx OUTPUT_DIR` | FX30 6.01 AArch64 模块可校验和导出 | 核对 SHA-256、重导出、同名冲突；真机加载单独验收 |
| RAMFX HS50 Lab（独立诊断包） | `Video Mode → 4K OG+PB (HS50 Lab)` | [布局、档位保护、恢复和构建](../ramfx/docs/og4-hs422.md)，仅 host 验证 | PAL HS50、Proxy Off；分别验 200M / 100M、3840×2560、HEVC 4:2:2 10bit、回放及 Standard 恢复；勿叠加 Pilot |
| RAMFX Still Fan（仅诊断包） | `System → Fan Control → Still Fan` | [Host 测试、构建与分片模拟](../ramfx/docs/still-fan.md)，未做 RAMFX 真机验收 | 照片待机 + Auto；先只读，再核对 0 → 7 → 0、实际风量、取消/返回和 Reset；异常不重发 |
| PDT 隐藏连拍 | 主菜单 6 → 1 | `burst` / `single` 有真机验证记录 | 成对字段读回，测持续张数和帧率，恢复 Single 或快照 |
| Open Gate | 主菜单 3，开发选项有检查、导出与 dry-run | 公开 kit 有 FX30 6.01 录制验证 | 按对应格式和制式测试，检查回滚、样片尺寸和帧率 |
| Pilot 框架 | 主菜单 6 → 3 | [AP / CP / DSO 离线验证](15-install-integrity.md) | 旧计划不作首次安装来源；真机冷启动后另行复核 |
| Pilot SD / OG / 超采 | 主菜单 6 → 2，独立 `pilot/` 工具 | 见 Pilot 各自的机型、制式和样片记录 | 单独验包、装载与撤销；RAMFX 回归不调用 Pilot |
| QEMU 及 RAMFX 原厂菜单 | `ramfx/start.sh`、`qemu/start.sh` | 启动、输入、菜单挂载、RAW/Burst setter 读回有 QEMU 证据 | 验键、触控、菜单往返与退出，记录 guest 稳定性 |
| Creative Look 只读采集 | 主菜单 4 → 5（计划）、6（采集）、7（分析） | 真机已采到 Lmat 与模式索引页 | 核对目标页、系数指纹、临时库清理与 Stop |
| Creative Look 名称 | QEMU RAMFX → Creative Looks → 原厂 Creative Look 页面 | Fuji、Leica、FL2–FL3 各 16 槽截图通过 | 分别核对左侧图标、右侧名称及 Stock 回退 |
| Creative Look 系数 | `ramfx/tools/cl_composite.py`、`ramfx/tools/restore-lmat-stock.py` | 三包已在指定 QEMU 会话写入并读回，Stock 经脚本恢复 | 见第 4 节；菜单自动写入、真机成像、Gamma/Chroma 应用待验收 |
| a6700 风格快门音效 | RAMFX 路线图待办 | 已列测试项 | 事件、单次播放、连拍积压、静音、真机听感 |

## 2. 更新后的最短回归

1. 检查工作树和制品版本。核对用户运行入口与 README 一致。用中文及英文各走一遍功能入口，写入类确认弹窗优先测试取消路径。
2. 测预编译 RAMFX 导出。首次导出、同哈希重导出均应成功，碰到不同内容的同名文件应保留该文件。维护者另用 `ramfx/build-camera.sh` 生成制品，核对 AArch64、GLIBC 符号上限和发布 SHA-256。用户端只需要 Python。
3. 对变更过的模拟功能跑一次原厂及 RAMFX 对照。Windows 执行 `wsl --shutdown` 后等 10 秒，再在 Ubuntu 启动最新源码。快照恢复使用快照所带的模块，验证新构建时用冷启动。
4. 对变更过的真机功能先走只读，通过后再按对应功能的写入与恢复流程验收。以返回值、读回、样片分别做记录。
5. 保存本轮提交号、模块 SHA-256、运行目录和通过截图。真机私有快照、固件及本地 QEMU 大文件留在本地。

## 3. 执行顺序与排错

### QEMU 与 RAMFX

在 WSL Ubuntu 以 root 运行：

```bash
bash ramfx/start.sh --native-menu --web
```

默认冷启动仅走首次引导。恢复已设置好的菜单快照用 `--restore-menu --web`。长运行时才显式考虑 `--power-save-off`，它会增加逐键引导。

启动通过需要 `FX30_GUEST_READY`、`FULL_SOUND_OWNER_READY`、`FX30_SESSION_APP_STARTED`，并看到 `FX30_RAMFX_MENU PUBLISHED`。网页操作前查 `NAVLOOP_START` 和 `TOUCH_READY`。进 RAMFX 后测试选择、返回并重新打开，检查高亮、提交槽号及读回相符。网页按键显示已注入只说明注入链收到了请求，验收还需确认画面发生预期变化。

如果画面冻结，先保留 `console.log`、`navdriver.log`、截图及 `IMLOG`。查看 guest 异常、串口和触控探针。如果按键接收线程仍有活动、串口可用、触控探针失败，按 UI 处理停滞记录。此前的 Leica 扫描遇过该症状，根因尚未定位。黑屏另查省电计时。修改内存布局前读 [QEMU 启动与 slab 取证](5-qemu.md)。

### USB 状态与真机回滚

PDT 逻辑为 MSC → Senser 认证 → HASP 与版本读取 → 保存快照 → 预览或写入 → 读回 → `StopSenser`。失败时也尝试退出服务会话。下一次操作前确认重新枚举为 MSC，避免将上一次连接记录当作本次状态。

PDT 写入后按脚本提示断开 USB、取出电池至少 30 秒、重新开机，并使用样片或帧率证据核实。PDT 回滚用明确的原厂值或完整快照。RAMFX 的菜单挂载随进程消失，菜单调用原厂 setter 后留下的设置需另验恢复。持久固件部署前按仓库纪要清理 WBI。见 [PDT](3-pdt.md)、[RAW 菜单补丁](6-raw-menu-patch.md) 和 [RAW ADC](4-raw-adc.md)。（注：PDT RAW 格式写入与一次性 ADC14 helper 已从 fx30.py 退役，RAW/ADC14 统一走 RAMFX/Pilot；6、4 两篇保留为历史证据。）

## 4. Creative Look 回归

### 菜单名称

先在非 Intelligent Auto 模式关闭 Picture Profile，再从原厂菜单或 Fn 打开 Creative Look。在左侧列表滚动，逐项截图。每帧核对左侧高亮和右侧名称，重复帧不计入。先验普通槽 10 项，再验自定义槽 6 项。

| 基础槽 | Stock | FL2–FL3 | Fuji | Leica |
|---|---|---|---|---|
| ST | ST | ST | Provia | Leica Classic |
| PT | PT | PT | Astia | Leica Contemporary |
| NT | NT | NT | NT | NT |
| VV | VV | VV | Velvia | Leica Eternal |
| VV2 | VV2 | VV2 | Classic Neg. | Leica M9 CCD |
| FL | FL | FL | Classic Chrome | Leica Chrome |
| IN | IN | FL2 | Pro Neg. Hi | Leica Brass |
| SH | SH | FL3 | Eterna | Leica Teal |
| BW | BW | BW | Acros | Leica Mono HC |
| SE | SE | SE | SE | SE |

自定义槽 `1ST / 2FL / 3IN / 4SH / 5VV2 / 6BW` 保留左侧编号，右侧取对应基础风格名称。切到 Stock 后复核原厂名。现有 QEMU 的 Preview 入口用于名称验证。

### 采集、系数生成、写入与恢复

1. 只读采集用 `python tools/fx30_cl_capture.py plan` 确认范围。通过 `fx30.py` 录入相机菜单实际显示的版本。当前捕获流程按 6.01 校验，采集后确认临时捕获库移除并发出 Stop。
2. 运行 `python tools/fx30_cl_capture.py analyze CAPTURE_DIR`。基准页包括 `0x01329000` 起的 Lmat 页以及 `0x015CE000`。曾读到模式索引 `00 01 02 03 04 05 06 07 08 09`，并核对五个基准槽的完整 SHA-256。
3. 运行 `python ramfx/tools/cl_composite.py` 检查 Gamma 解码与矩阵数学。用 `python ramfx/tools/cl_composite.py --fixture CAPTURE_DIR PACK OUTPUT_BIN` 生成独立系数副本，`PACK` 为 `fl2fl3`、`fuji` 或 `leica`。输出分别为 4、7、7 组辅助槽，脚本验证读回与恢复。原厂 CP 读取函数的独立模拟也验证过矩阵展开与恢复。
4. QEMU 会话写入前重新确定进程、运行目录、内存表和原厂值。此前两份 guest RAM 表分别写入三包并读回，三包共用辅助槽。运行时地址随实例变化，旧地址与备份只对应原会话。恢复脚本在同一实例上核对当前包数据，再恢复索引表和 14 个辅助槽。已验证重复恢复会报告已是 Stock。
5. 当前尚无菜单联动的系数写入或恢复。将来接通时，逐次验 Stock → FL2–FL3 → Fuji → Leica → Stock，分别检查两份系数与索引的读回、异常回滚和切包后实际读取。恢复名称和恢复系数各需证据。重启清除临时 QEMU RAM 改动。
6. 真机成像先做原厂基线，再验证单槽写入和恢复。固定光源、曝光、白平衡、格式和解码路径，拍原厂、应用、恢复三段色卡。完整滤镜包的 Gamma 和 Chroma 写入分别验收。现有 QEMU 系数读回不能代替真机成像。

细节见 [RAMFX 历史与证据](../ramfx/docs/ramfx-history.md)、[RAMFX 维护](12-ramfx-maintenance.md) 和 [已验证内容索引](13-tested-content-index.md)。（原 `ramfx/test-plan.md`、`ramfx/evidence/cl1-cpapp-recon.md`、`ramfx/RAMFX-HANDOFF.md` 为本地工作文档，未入库。）

## 5. 每轮验收记录

| 字段 | 本轮填写 |
|---|---|
| 日期、Git 提交、工作区状态 |  |
| 真机机型和菜单固件版本，或 QEMU 实例与启动参数 |  |
| 模块或补丁 SHA-256 |  |
| 本轮变更与受影响功能 |  |
| 通过、失败、未测及对应截图或日志 |  |
| 写入前快照、读回、恢复结果 |  |
| 本轮放行范围与未完成项 |  |

### 2026-12-29 · FX30 6.01 Pilot 非视频开发验证

`2afe9d7` 加本地工作区；冻结菜单 `da953d82…`，组合 14 模块校验清单摘要 `34a96ba323dbdcc9…`。默认 10、Monitor 12，另有单项隔离构建。[核对表](../pilot/docs/nonvideo-matrix.md) 记录 SDK 大小差异、主机测试、未验证项及恢复边界。未更换框架、未写卡或上机。
