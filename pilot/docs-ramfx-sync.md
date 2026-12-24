# RAMFX ↔ Pilot 同步基线（FX30 6.01）

本文件记录 RAMFX 正式版功能向 Pilot 模块的移植状态。
两条线仍然独立构建、独立加载；同步的是行为约定和测试边界，不共享 SO 或源码入口。

## 移植状态（2026-12 全量移植完成）

| 功能 | RAMFX 正式版 | Pilot 模块 | 状态 |
|---|---|---|---|
| Creative Look | cl.c 矩阵引擎：Original/FL2+FL3/富士/徕卡，CP 事务+回滚+recovery | `pilot_looks` | **完整移植**。cl-data.h 字节一致；事务/回滚/identify_pack 逐行一致；RECOVERY 常开 |
| ADC14 | adc14.c 状态机 + selector force/restore；混合表拒绝；只能经 Stock 中转 | `pilot_adc14` | **完整移植**。decode/事务/selector 逐行一致；导出 `pilot_adc14_change/probe` 供跨模块调用 |
| RAW↔ADC14 联动 | menu-core.c `sync_raw_adc`：加载时+RAW 变更时同步，3 次重试 250ms | `pilot_stills` | **完整移植**。含 burst-single 规范化；不支持的 drive 状态拒绝 clobber（与 ramfx_burst_select 一致）；dlsym 惰性解析应对模块加载顺序 |
| RAW/Drive 控制 | raw/burst 选择 | `pilot_stills` | 已有实现 + 联动；restore 路径现在同样回同步 ADC14 |
| 录制设置/画质阶梯 | record 菜单动态枚举+回滚+区域门控 | `pilot_opengate`（recording.inc） | **此前已存在等价实现**，未重复移植（避免双写竞争） |
| OG 机内回放修复 | og4-playback.c 三态机（stock↔decoder↔geometry），/dev/mem VA 别名映射，缓存维护，回滚失败锁 Cold Boot | `pilot_opengate`（pilot_playback.c） | **完整移植**。pb_data.h/pb_exact.h 字节一致；配对语义：进 OG 末尾启用、离 OG 最先拆除、失败整体回滚 |
| native guard | og4-native-guard.c：format/rate/quality setter 挂钩 + HS 4:2:2 行隐藏 | `pilot_opengate` enforcement | **等价覆盖**。pilot OG 仅 XAVC-S，HS 路径在入口即拒，HS 专用 guard 无意义 |
| 风扇 | 策略控制 | `pilot_fan` | 此前已等价 |

## 未移植（按正式版范围原则排除）

- 5.7K OG（从未在任何相机运行过）
- HS AP 实验配置、传感器诊断/trace、LOOK_TONE 诊断引擎、CL_RB_SWAP 实验室面
- QEMU 回放实验固定件（pb_run fixture、failure injection）
- 诊断菜单入口（Diagnostics/ADC14 Test/Sensor Trace/Beta 标签均不进正式包）

## 跨模块约定

- `pilot_adc14_change(mode)` / `pilot_adc14_probe()`：visibility default 导出；
  调用方（stills）用 `dlsym(RTLD_DEFAULT)` 惰性解析。mode：1=A100 control、
  2=A000 candidate、3=restore stock（矩阵+selector）、4=仅 force selector A000。
  rc 1 成功；-1/-2 可重试；其余失败不得重试。
- `pilot_opengate_mode()`：0 stock / 1 OG4K / 2 HDOS，迁移中返回 -1。
- ADC14 状态机（cpapp-b-stock 0x118dc0 布局）：byte5/byte9 选择子，
  state=(b5==0xa1)*2+(b9==0xa1)：0=A000/A000、1=Stock A000/A100、2=Mixed（拒绝）、3=A100/A100。
  事务目标：mode1→3、mode2→0、mode3→1；state≠1 且 target≠1 时拒绝（只能经 Stock 中转）。

## 构建与验证

```bash
export PILOT_A6700_SYSROOT=/root/fx30/fx30-qemu/runtime/analysis/menu-root
bash pilot/modules/tests/run.sh      # host 测试：stills/recording/fan/probes
bash pilot/modules/build-sync.sh     # 全量 11 模块 SD 包
```

注意：**upstream 子模块必须使用仓库锁定的提交**（4daac1e）。漂移到的更新版
（368e58e）引入了 `__isoc23_sscanf`（相机 glibc 2.25 没有）和 DETAIL_UPDATE 宏
布局变化，menu_ui 链接与 navigation host 测试都会断。这不是移植代码的问题。

输出只写入 `pilot/local/sync/device/`，不会自动写卡。验证要求：

- 所有模块为 FX30 model；
- GLIBC 最高版本为 `GLIBC_2.17`；
- `modules.json` 与 `SHA256SUMS` 同步生成；
- Pilot 不加载 RAMFX SO，RAMFX 也不加载 Pilot 模块。

## 版本记录

- RAMFX 正式版：ADC14 RAW 联动、Stock selector 恢复、Creative Look recovery、OG 回放配对。
- Pilot 移植版：上述全部功能移植完成；fwverify 补 pilot_module_init 导出修复
  （此前发货的 SO 从未真正可加载）；build-sync 补 files 数组收集修复。

真机最终验收仍需分别进行，Pilot 的读出结果不能替代 RAMFX 的 A000/A100 和 ARW 出片验收。
回放修复在真机的验收标准：OG 片段在机内相册可正常播放、缩略图正常、无花屏。
