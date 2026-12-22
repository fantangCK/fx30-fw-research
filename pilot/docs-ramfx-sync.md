# RAMFX ↔ Pilot 同步基线（FX30 6.01）

本文件记录 RAMFX 正式版最近稳定更新在 Pilot 测试模块中的对应状态。
两条线仍然独立构建、独立加载；同步的是行为约定和测试边界，不共享 SO 或源码入口。

## 已同步约定

| 行为 | RAMFX 正式版 | Pilot 测试模块 |
|---|---|---|
| RAW | Uncompressed/Lossless 使用 A000/A000；Compressed 恢复 Stock A000/A100 | `stills` 负责 RAW/Drive 原厂 setter；`adc14` 负责 CP 读取，不宣称真实位深 |
| 无压缩连拍 | 正式版限制 Single，debug 版允许测试 | `stills` 在无压缩时阻止连续 Drive，并在恢复前检查外部状态 |
| ADC14 | 加载时自动同步；切回 Compressed 恢复 CP 与 selector | 保持只读探针，避免 Pilot 误写 RAMFX 的 CP 地址 |
| Creative Look | 支持加载前已有 Look 状态的 recovery，避免首次操作 Look Failed | `looks` 保持只读索引检查，不切换滤镜 |
| 风扇 | 正式版不暴露诊断菜单 | `fan` 保留独立的策略测试和二次确认 |
| 诊断入口 | 正式版移除 Diagnostics、ADC14 Test、Sensor Trace、Beta 标签 | 诊断能力只存在于明确的 Pilot 测试模块，不进入正式包 |

## 构建与验证

```bash
cd /root/fx30
export PILOT_A6700_SYSROOT=/root/fx30/fx30-qemu/runtime/analysis/menu-root
bash pilot/modules/tests/run.sh
bash pilot/modules/build-sync.sh
```

输出只写入 `pilot/local/sync/device/`，不会自动写卡。验证要求：

- 所有模块为 FX30 model；
- GLIBC 最高版本为 `GLIBC_2.17`；
- `modules.json` 与 `SHA256SUMS` 同步生成；
- Pilot 不加载 RAMFX SO，RAMFX 也不加载 Pilot 模块。

## 版本记录

- RAMFX 正式版：ADC14 RAW 联动、Stock selector 恢复、Creative Look recovery。
- Pilot 同步版：stills 的 RAW/Drive 互斥和安全恢复、adc14/looks/fan 独立测试模块、统一构建清单。

真机最终验收仍需分别进行，Pilot 的读出结果不能替代 RAMFX 的 A000/A100 和 ARW 出片验收。
