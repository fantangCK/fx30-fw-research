# FX30 Pilot

Pilot 相关内容是独立子项目，根 README 不覆盖本文档。

**与 ramfx 的边界**：pilot 拥有 Pilot 框架适配、OG/超采、raw/burst/cardspeed
等运行时模块；ramfx 拥有 QEMU 原生菜单实验和 CL 滤镜线。两边不共享构建入口，
不把对方源码作为实现依赖。`pilot/tools/` 是 pilot/OG 专属 host 工具；ramfx 下
不再保存 OG 工具。交叉引用只允许作为已冻结证据，不构成任务所有权转移。

**日志分离**：pilot 线所有主机侧状态都在 `pilot/local/` 下
（`device/state/` 备份、`device/flash/` 计划与 DSO、`logs/flash/` 操作日志、`logs/sd/`、
`device/backups/sd/`），不写 ramfx 会话目录、`dumps/` 或 `reference/`。

## 文档

- [本地工作区与离线校验](docs/local-workspace.md)：新实验先分配独立 run，结束前执行 `python -B pilot/tools/check_local_layout.py --strict`。

- **[HANDOFF.md — 项目移交提示词（先读这个）](HANDOFF.md)**
- [主机工具索引、旧命令迁移与测试](tools/README.md)
- [FX30-OG-HANDOFF.md — Open Gate 专项证据分级](FX30-OG-HANDOFF.md)
- [docs/fx30-porting-plans.md — 上游模块移植方案总集](docs/fx30-porting-plans.md)

## 当前状态

- FX30 6.01 QEMU 中已验证：框架加载、Pilot 菜单入口、子菜单、模块详情和返回导航。
- `pilot/pilot_flash.py` 是**真机框架注入/还原工具**（AP/CP/WBI，写固件，
  自动备份到 `pilot/local/device/state/`）；`fx30.py` 主菜单第 6 项第 3 个子菜单
  接入。AP、CP、DSO 均以 `pilot/upstream` 锁定的 Himpq/Pilot 为准，见[完整性检查](../docs/15-install-integrity.md)。
- `pilot/modules/` 下的本地模块与官方菜单宿主组成十模块包，详见下表。
- `burst` 模块的 QEMU 运行时内存补丁已确认；`raw` 模块使用同一机制，其 15 字节目标与已验证的 v2 RAW 菜单补丁一致。
- 主菜单 6 → 2 的 SD 卡工具只部署模块和读取日志，不安装框架，不写固件。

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
python pilot/pilot_flash.py dso-build     # WSL 本地构建 FX30 AP writer 与 DSO
python pilot/pilot_flash.py doctor        # 离线自检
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
  modules/videomodel/    # 4K OG/HD 超采/5.7K OG 模块 + P29 回放修复离线工具
  modules/monitor/       # 可选 LAB：OPD 监看（默认不进包）
  modules/precapture/    # 可选 LAB：预拍摄环（默认不进包）
  modules/usbssd/        # 可选 LAB：统一 USB 主机、存储与外录诊断（默认不进包）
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

`pilot/modules/videomodel/build.sh` 生成 `pilot_videomodel.so`，需要 Pilot 的菜单和 CP 内存 API。机内操作使用 Pilot 自己的状态机，切换 OG 与 HD OS 时先恢复当前模式。

| 菜单 | 规格与操作 |
|---|---|
| Open Gate | XAVC S 4K 23.98p（NTSC）或 25p（PAL）。选择不匹配的制式会拒绝写入。启用成功末尾自动配机内回放修复；离开 OG 时回放修复先拆。 |
| OG Recording Quality | 已启用 OG 且格式、帧率、Proxy 和 S&Q 状态正确时，选择 60M 4:2:0、100M 4:2:0 或 4:2:2。4:2:2 为 NTSC 100M、PAL 140M。写入后读回，不匹配时尝试恢复原值。 |
| Oversampling | HD 59.94p（NTSC）或 50p（PAL），CP 改动复用既有 HD OS 引擎。录制使用原厂 XAVC S HD 对应帧率和码率设置。 |
| Restore Stock | 恢复当前模式的 CP/AP 改动。测试结束后核对原厂录制设置。 |

HD OS 应在原厂传感器窗口下测试。2K OS、其他 OG 分辨率和 CL 不在本次模块验收范围。真机与 QEMU 测试构建分开，制品编译通过后仍需分别确认菜单、读回和恢复。真机样片另验。部署前核对 [Pilot SD 工具](sd.md)。

## FX30 6.01 Pilot 分模块测试包

在 WSL 的仓库根目录运行 `bash pilot/modules/tests/run.sh`，再设置 `PILOT_A6700_SYSROOT` 为 FX30 解包根目录、`PILOT_SDK` 为冻结的 FX30 菜单 SDK 绝对路径（菜单基线哈希由 `tools/build-device-menu.sh` 校验），运行 `bash pilot/modules/build-sync.sh`。输出在 `pilot/local/device/sync/device/`，只包含模块、加载清单和校验文件，不含 Pilot 主程序。需先加载 `pilot_menu_ui.so`，其余按 `modules.json` 选择，不与旧 raw/burst/oversample 模块重复加载。

| Pilot 模块 | 菜单与边界 |
|---|---|
| raw | 原厂 RAW 文件类型联动 ADC14（用户确认真机成功）。含 RAW 的未压缩、无损压缩单拍请求 A000；连拍时拒绝该请求，不修改 Drive。其他已知组合恢复 Stock。 |
| videomodel | Video Settings 统一管理 Open Gate 和 Oversampling；5.7K OG 覆盖 S/HS/S-I 编码档并默认允许进入（测试），PILOT_OG57_HS422_LAB=1 追加 NTSC HS 4:2:2，仍有 Still 和回放保护；PILOT_OG57_LAB=0 关闭。编码表见 [docs/og57-codecs.md](docs/og57-codecs.md)。 |
| playback | 独立的 4K Open Gate 回放修复与画面设置。 |
| fan | Still Fan On/Off (experimental): one-shot UPM fan request in Still standby only. Exposes the native Always Off row without changing the selected policy. Display reflects controller confirmation, not measured RPM. |
| burst / cardspeed | 分别负责原厂连拍速度菜单和卡速限制。 |
| checks | System Diagnostics：按需读取最高温区、UPM 盒温、检查 LCD 命令表及 SDB 依赖，不写屏、不启动服务。 |
| menu_ui / fwverify | 菜单宿主和后台固件校验。 |
| looks | 完整 Creative Look 引擎（移植自 RAMFX cl.c）：Original/FL2+FL3/富士/徕卡四包，CP 事务+回滚+加载恢复。cl-data.h 与 RAMFX 字节一致。 |
| monitor / precapture | 可选 LAB 模块（PILOT_MONITOR_LAB / PILOT_PRECAPTURE_LAB，默认关）：OPD 测光示波/曲线/数据源；有界预拍摄环，需要显式帧源提供方，机身快门尚未接入。验收见 [docs/monitor-precapture.md](docs/monitor-precapture.md)。 |
| usbssd | 0.5.0 可选模块（`PILOT_USBSSD_LAB=1`）：外录开关、槽位、弹出和诊断。独立 Host 与原厂双槽代理核心已做主机测试，FX30 硬件和原厂接口尚未接通，不能实录。见 [移植状态](docs/usb-ssd-fx30.md)。 |

宿主测试和交叉编译不代表真机验收。

## RAMFX 同步基线

RAMFX 的最新稳定行为约定已同步到 Pilot 测试模块，但两条线仍保持独立构建和独立 SO。对应关系、构建命令和边界见 [docs-ramfx-sync.md](docs-ramfx-sync.md)。


### FX30 6.01 RAW / ADC14 测试包

- 单拍、主槽 0x387：RAW、RAW+JPEG、RAW+HEIF 内未压缩和无损压缩均请求 A000，普通压缩请求 Stock。JPEG、HEIF 的目标为 Stock。0x38D/0x393 均为只读菜单。切换文件格式本身不触发 CP 写入。
- ADC14 selector 写入要求**运行中的 CP 已带 UIPC hook+handler**。CP DMA 读取成功只证明能读，不证明能补丁代码区。`System Diagnostics → CP UIPC Bridge` 只读比较 `/cp/cpapp-b.bin` 与当前 CP RAM：`Not installed` 表示需要正规 `cp-install` 流程；`RAM stock/file ready` 表示文件已补丁但运行态仍是 stock，优先按 WBI/冷启动处理；`Hook only!` 或 `Foreign/mixed` 禁止继续写入。桥缺失时 RAW 联动在实际 CP 写入前拒绝，日志为 `stage=uipc-* ... rc=-9`，这不是 ADC14 表或菜单参数问题。
- `System Diagnostics → ADC14 Selector Status` 显示最近一次双选择器读回，不是位深测量。`Stock, want A000` 或 `A000, want Stock` 表示状态不一致；暂停拍摄，切回单拍，在主槽重新确认 RAW 类型并核对。`Recovery required` 表示本次会话不再允许联动写入，不要反复重试。
- 只读 watchdog：开机后每 2 秒检查主槽，读取失败退避到 16 秒；唤醒时继续比较原厂设置和 CP，不根据旧请求写入。尚无可靠拍摄空闲信号，禁止后台自动重放。真机需验证单拍、连拍、切换格式、休眠、拔电冷启、双卡和成对 ARW；QEMU 无真实 CP。
