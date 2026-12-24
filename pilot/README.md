# FX30 Pilot

Pilot 相关内容是独立子项目，根 README 不覆盖本文档。

**与 ramfx 的边界**：pilot 拥有 Pilot 框架适配、OG/超采、raw/burst/cardspeed
等运行时模块；ramfx 拥有 QEMU 原生菜单实验和 CL 滤镜线。两边不共享构建入口，
不把对方源码作为实现依赖。`pilot/tools/` 是 pilot/OG 专属 host 工具；ramfx 下
不再保存 OG 工具。交叉引用只允许作为已冻结证据，不构成任务所有权转移。

**日志分离**：pilot 线所有主机侧状态都在 `pilot/local/` 下
（`device-state/` 备份、`flash/` 计划与 DSO、`flash-logs/` 操作日志、`sd-logs/`、
`sd-backups/`），不写 ramfx 会话目录、`dumps/` 或 `reference/`。

## 文档

- **[HANDOFF.md — 项目移交提示词（先读这个）](HANDOFF.md)**
- [FX30-OG-HANDOFF.md — Open Gate 专项证据分级](FX30-OG-HANDOFF.md)
- [docs/fx30-porting-plans.md — 上游模块移植方案总集](docs/fx30-porting-plans.md)

## 当前状态

- FX30 6.01 QEMU 中已验证：框架加载、Pilot 菜单入口、子菜单、模块详情和返回导航。
- `pilot/pilot_flash.py` 是**真机框架注入/还原工具**（AP/CP/WBI，写固件，
  自动备份到 `pilot/local/device-state/`）；`fx30.py` 主菜单第 6 项第 3 个子菜单
  接入。DSO 从 GitHub release 下载（钉死 SHA-256）或用本地重建件。
- `pilot/modules/` 下是独立的运行时内存补丁模块源码：`raw`、`burst`、`cardspeed`、`opengate`（4K OG/HD 超采 apply/restore 状态机，未运行验证）、`oversample`（HD50/59.94 手动读出，实验性）。
- `burst` 模块的 QEMU 运行时内存补丁已确认；`raw` 模块使用同一机制，其 15 字节目标与已验证的 v2 RAW 菜单补丁一致。
- 真机框架安装不在本仓库范围内。这里的 SD 卡工具只部署模块和读取日志，不安装 Pilot 框架，不写固件。

其他文档：

- [SD 卡部署与离线检查](sd.md)
- [QEMU 移植要点](qemu-porting.md)
- [cardspeed 实验模块](modules/cardspeed/README.md)
- [二进制存档说明](binaries/README.md)

## 工具

```bash
python pilot/fx30_pilot.py plan
python pilot/fx30_pilot.py doctor
python pilot/fx30_pilot.py sd-list --card F:/
python pilot/fx30_pilot.py sd-logs --card F:/
python pilot/fx30_pilot.py fw-check /path/to/appFw.so
python pilot/fx30_pilot.py still-read /path/to/pdt-snapshot.bin

python pilot/pilot_flash.py plan          # 注入/还原流程说明
python pilot/pilot_flash.py doctor        # 离线自检
python pilot/pilot_flash.py dso-download  # 下载框架 DSO
python pilot/pilot_flash.py ap-prepare    # 相机只读预检（连接相机）
```

也可以使用仓库根目录的 `python fx30.py` 进入 Pilot SD 卡、固件注入与离线检查菜单。

## 目录

```text
pilot/
  fx30_pilot.py        # 主机侧 CLI（SD 卡模块 / 离线核对，不装框架）
  pilot_flash.py       # 真机框架注入/还原 CLI（AP/CP/WBI，写固件，自动备份）
  modules/raw/         # RAW 菜单运行时补丁模块源码
  modules/burst/       # 连拍菜单运行时补丁模块源码
  modules/cardspeed/   # 媒体速率检查绕过模块源码（实验性）
  modules/opengate/    # 4K OG/HD 超采模块 + P29 回放修复离线工具
  modules/oversample/  # HD50/59.94 超采切换源码（实验性，未链接）
  qemu/                # QEMU 构建、补丁和启动适配
  binaries/            # 二进制存档说明；部分二进制不入库
  tools/               # pilot/OG 专属 host 工具
  evidence/            # 可入库的 pilot 证据文档与精选帧证据
  upstream/            # 上游 Pilot submodule
  local/               # 本地日志和 SD 备份，不入库
```

初始化上游：

```bash
git submodule update --init --recursive pilot/upstream
```

## Pilot Video Modes 模块 · OG / HD OS

`pilot/modules/opengate/build.sh` 生成 `pilot_opengate.so`，需要 Pilot 的菜单和 CP 内存 API。机内操作使用 Pilot 自己的状态机，切换 OG 与 HD OS 时先恢复当前模式。

| 菜单 | 规格与操作 |
|---|---|
| Open Gate | XAVC S 4K 23.98p（NTSC）或 25p（PAL）。选择不匹配的制式会拒绝写入。启用成功末尾自动配机内回放修复；离开 OG 时回放修复先拆。 |
| OG Recording Quality | 已启用 OG 且格式、帧率、Proxy 和 S&Q 状态正确时，选择 60M 4:2:0、100M 4:2:0 或 4:2:2。4:2:2 为 NTSC 100M、PAL 140M。写入后读回，不匹配时尝试恢复原值。 |
| Oversampling | HD 59.94p（NTSC）或 50p（PAL），CP 改动复用既有 HD OS 引擎。录制使用原厂 XAVC S HD 对应帧率和码率设置。 |
| Restore Stock | 恢复当前模式的 CP/AP 改动。测试结束后核对原厂录制设置。 |

HD OS 应在原厂传感器窗口下测试。2K OS、其他 OG 分辨率和 CL 不在本次模块验收范围。真机与 QEMU 测试构建分开，制品编译通过后仍需分别确认菜单、读回和恢复。真机样片另验。部署前核对 [Pilot SD 工具](sd.md)。

## FX30 6.01 Pilot 分模块测试包

在 WSL 的仓库根目录运行 `bash pilot/modules/tests/run.sh`，再设置 `PILOT_A6700_SYSROOT` 为 FX30 解包根目录，运行 `bash pilot/modules/build-sync.sh`。输出在 `pilot/local/sync/device/`，只包含模块、加载清单和校验文件，不含 Pilot 主程序。需先加载 `pilot_menu_ui.so`，其余按 `modules.json` 选择，不与旧 raw/burst/oversample 模块重复加载。

| Pilot 模块 | 菜单与边界 |
|---|---|
| stills | RAW、Drive、Restore Still Settings。无压缩与连拍互斥，恢复时检查外部改动。RAW 变更与 ADC14 联动：无压缩/无损强制 A000 选择子，压缩恢复 Stock；模块加载时按开机状态补同步（重试 3 次）。 |
| opengate | Recording Setup、4K OG、HD OS、Restore Stock。4K OG 配对机内回放修复（进 OG 末尾启用、离 OG 最先拆除、失败整体回滚）；Playback fix 行只读显示三态。未移植 5.7K。 |
| fan | Fan Policy、Always Off 二次确认、Restore Fan。关闭风扇有过热风险；仅读回策略，不能保证 Still 常开。退出前恢复。 |
| adc14 | 完整 CP 枚举表事务引擎（移植自 RAMFX adc14.c）：混合表拒绝、只能经 Stock 中转、selector force/restore。导出 pilot_adc14_change/probe 供 stills 联动。 |
| looks | 完整 Creative Look 引擎（移植自 RAMFX cl.c）：Original/FL2+FL3/富士/徕卡四包，CP 事务+回滚+加载恢复。cl-data.h 与 RAMFX 字节一致。 |

各模块通过 PilotUiOption 注册；独立从 Pilot API 读取，不加载 RAMFX。宿主测试和交叉编译不代表真机验收。

## RAMFX 同步基线

RAMFX 的最新稳定行为约定已同步到 Pilot 测试模块，但两条线仍保持独立构建和独立 SO。对应关系、构建命令和边界见 [docs-ramfx-sync.md](docs-ramfx-sync.md)。

