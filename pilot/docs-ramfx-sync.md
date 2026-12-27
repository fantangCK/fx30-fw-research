# RAMFX ↔ Pilot 同步基线（FX30 6.01）

本文件记录 RAMFX 正式版功能向 Pilot 模块的移植状态。
两条线仍然独立构建、独立加载；同步的是行为约定和测试边界，不共享 SO 或源码入口。

## 移植状态（2026-12 全量移植完成）

| 功能 | RAMFX 正式版 | Pilot 模块 | 状态 |
|---|---|---|---|
| Creative Look | cl.c 矩阵引擎：Original/FL2+FL3/富士/徕卡，CP 事务+回滚+recovery | `pilot_looks` | **完整移植**。cl-data.h 字节一致；事务/回滚/identify_pack 逐行一致；RECOVERY 常开 |
| ADC14 | CP 事务与选择器 | `pilot_raw` | 内置后端，不再单独加载 |
| RAW↔ADC14 联动 | RAW 变更同步 | `pilot_raw` | 原厂 0x387 命令确认后读回；未压缩和无损压缩单拍请求 A000，不改 Drive |
| RAW/Drive 控制 | raw/burst 选择 | `pilot_raw`、`pilot_burst` | 仅用原厂菜单，不再提供 Stills 会话恢复 |
| 录制设置/画质阶梯 | record 菜单动态枚举+回滚+区域门控 | `pilot_opengate`（recording.inc） | **此前已存在等价实现**，未重复移植（避免双写竞争） |
| OG 机内回放修复 | og4-playback.c 三态机（stock↔decoder↔geometry），/dev/mem VA 别名映射，缓存维护，回滚失败锁 Cold Boot | `pilot_playback`（pilot_playback.c） | **完整移植**。pb_data.h/pb_exact.h 字节一致；配对语义：进 OG 末尾启用、离 OG 最先拆除、失败整体回滚 |
| native guard | og4-native-guard.c：format/rate/quality setter 挂钩 + HS 4:2:2 行隐藏 | `pilot_opengate` enforcement | **等价覆盖**。Pilot now validates native S/HS banks; HS 4:2:2 rows are inhibited, not hidden. Recording remains unverified. |
| 风扇 | 策略控制 | `pilot_fan` | 此前已等价 |

## 未移植（按正式版范围原则排除）

- 5.7K OG 尚未在 Pilot 验收。
- HS AP 实验配置、传感器诊断/trace、LOOK_TONE 诊断引擎、CL_RB_SWAP 实验室面
- QEMU 回放实验固定件（pb_run fixture、failure injection）
- 诊断菜单入口（Diagnostics/ADC14 Test/Sensor Trace/Beta 标签均不进正式包）

## 跨模块约定

- `pilot_adc14_change(mode)` / `pilot_adc14_probe()`：visibility default 导出；
  RAW 模块内部直接调用。mode：1=A100 control、
  2=A000 candidate、3=restore stock（矩阵+selector）、4=仅 force selector A000。
  rc 1 成功；-1/-2 可重试；其余失败不得重试。selector 写入前先只读核对运行中
  CP UIPC hook+handler；缺失/foreign 时 rc=-9、stage=`uipc-*`，表示未尝试任何 CP 写入。
- `pilot_opengate_mode()`：0 stock / 1 OG4K / 2 HDOS，迁移中返回 -1。
- ADC14 状态机（cpapp-b-stock 0x118dc0 布局）：byte5/byte9 选择子，
  state=(b5==0xa1)*2+(b9==0xa1)：0=A000/A000、1=Stock A000/A100、2=Mixed（拒绝）、3=A100/A100。
  事务目标：mode1→3、mode2→0、mode3→1；state≠1 且 target≠1 时拒绝（只能经 Stock 中转）。

## 构建与验证

```bash
export PILOT_A6700_SYSROOT=/root/fx30/fx30-qemu/runtime/analysis/menu-root
bash pilot/modules/tests/run.sh      # host 测试：raw/recording/fan/probes
bash pilot/modules/build-sync.sh     # 全量 10 模块 SD 包
```

保持官方 upstream 不变；导航测试直接编译同版本官方 fixture。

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


### FX30 6.01 — Video Settings / Playback and Display

`pilot_opengate.so` uses the native Sony profile rather than writing a default.
Select the codec in Standard first; return to Standard before changing codec.
S 4K: NTSC 23.98p, PAL 25/50p. HS 4K: NTSC 23.98p (100/50/30M),
PAL 50p (150/75/45M), 4:2:0 10-bit only. No HS value 9 at 50p.
S HD Oversampling: NTSC 23.98/29.97/59.94p, PAL 25/50p; native quality banks.
These are menu policies, not evidence of successful recording or playback.
HS Open Gate has a reported reboot risk; do not deploy on this evidence.

`pilot_playback.so` is required for 4K Open Gate, not Oversampling. It owns
playback transitions and the next-entry 3:2 screen preference. This is not an
anamorphic lens de-squeeze implementation. A6700 addresses must not be used.
The two modules must be rebuilt together; do not mix an older combined video
module with the standalone playback module. Restore Standard before disabling.
