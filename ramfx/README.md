# RAMFX — FX30 6.01

RAMFX 是 FX30 6.01 的临时机内菜单，独立构建和加载，不依赖 Pilot。菜单与补丁驻留在运行内存中，不固化 AP/CP。USB 投递会临时写入服务文件，清理文件不会卸载已加载的菜单。拔电冷启动会移除 RAMFX，但原厂设置可能保留。

## 文档导航

| 需要查什么 | 入口 |
|---|---|
| 正式包与适用范围 | [发布说明](release/fx30-6.01-ramfx-formal/RELEASE.md) · [OG / HD OS 支持矩阵](docs/og-os-support-matrix.md) |
| RAW / ADC14 证据 | [模式读回](../docs/7-adc14-mode-trace.md) · [ARW 样片分析](../docs/10-arw14-analysis-2026-12-23.md)；模式选择不等于最终位深验收 |
| 开发与验收 | [源码分区](modules/README.md) · [构建与 watchdog 规范](../docs/12-ramfx-maintenance.md) · [版本验收](../docs/14-version-validation.md) |
| HS50 独立实验包 | [4K OG + XAVC HS 50p 4:2:2 10bit](docs/og4-hs422.md)：PAL、Proxy 关闭，200M / 100M；仅完成离线验证。 |
| 诊断包 | [Still Fan 照片散热](docs/still-fan.md)：仅照片待机 + Auto，已做 host 验证，未上机，不在正式包中。 |
| 待开发功能 | [纯内存移植计划](../docs/16-ramfx-puremem-port-plan.md)：温度页、取景叠加和 OPD。 |
| LCD 校色研究 | [离线拟合](docs/lcd-calibration.md) · [AP 可行性](docs/lcd-calibration-feasibility.md) · [CP 静态分析](docs/lcd-calibration-cpapp-static-analysis.md)；与取景叠加分开 |
| 历史实验 | [播放与恢复记录](docs/playback.md) · [HS 帧率移植笔记](docs/hevc30-port-recipe.md) · [设计与测试历史](docs/ramfx-history.md)；不作为正式包支持清单 |

## 正式版行为

- `Uncompressed` / `Lossless` → ADC14 `A000/A000`
- `Compressed` → Stock `A000/A100`
- RAMFX 加载时自动按当前 RAW 模式同步，不需要再次点击 RAW 项
- 驻留 watchdog 会按当前 RAW 状态复查；电源键暖重启导致 CP selector 丢失时可自动恢复（拔电池冷启动仍会移除 RAMFX，不属于可恢复场景）
- 切回 Compressed 时同时恢复 CP 表和两个 selector 字节；Stock 已正确后不会每秒持续写 CP
- 重复选择当前 RAW 模式为幂等操作，不应出现 `RAW/ADC14 Unavailable`
- 正式版不包含 Diagnostics、ADC14 Test、Sensor Trace，也不含 Beta 标签
- Creative Look 启用 recovery：加载 RAMFX 前已有 Look 状态时，首次操作不应再出现 `Look Failed`
- Creative Look watchdog 会先 live probe index/grid/aux 状态；电源键暖重启导致 CP look pack 回 stock 时，按 RAMFX 中仍保存的 pack 幂等重放，mixed/foreign 状态拒绝写
- HS200M watchdog 会按 RAMFX 中的 45M/200M 选择复查六块 class-35 率控；电源键暖重启导致 av-cam 率控回 stock/半丢失时自动恢复，用户切回 45M 后不会被强行重写为 200M
- `Recording` 页的 HS Rung 行直接显示当前模式；子菜单首行是 Toggle，即使后续行在个别菜单状态下不显示也仍能切换 45M/200M

正式包：`release/fx30-6.01-ramfx-formal/`

最近正式包已完成 MSC 部署并返回 `TRIGGER_OK / PUBLISHED / completed`。

## 构建

必须在 WSL 原生 ext4 中构建，不能在 `/mnt/e` 直接编译：

```bash
cd /root/ramfx-src
sed -i 's/\r$//' build-package.sh build-camera.sh build-chunk-trigger.sh
bash build-package.sh /root/fx30/fx30-qemu/runtime/analysis/menu-root /root/ramfx-build/formal
```

构建入口已经适配清理后的目录：chunk trigger 位于
`modules/menu/diagnostics/chunk-trigger.c`。输出包含 `ramfx-menu.so`、
`ramfx-trigger.so` 和 `ramfx-parts/` 分片。

## MSC 部署

Windows 侧确认相机显示 MSC 后执行：

```powershell
python fx30.py load-ramfx-chunked --go --firmware-shown 6.01
```

成功标志：

```text
Trigger: TRIGGER_OK
RAMFX outcome: PUBLISHED
Stage: completed
```

## 真机验收

1. 先设置 `Lossless` 或 `Uncompressed`，无论 Single 还是 Burst，加载 RAMFX 后确认 ADC14 为 `A000/A000`。RAMFX 不修改用户 Drive Mode。
2. 切换 `Compressed`，确认恢复 `Stock A000/A100`。
3. 再切回 `Lossless` 或 `Uncompressed`，确认仍为 `A000/A000`。
4. 保持 `Lossless` 或 `Uncompressed`，用相机电源键正常关机再开机，等待约 1 秒后确认 ADC14/A000 联动恢复，并实际拍摄检查 ARW bit depth；Burst 组合另记录帧率和是否黑屏。
5. QEMU 只能验证菜单和内存路径，不能替代真机出片验证；QEMU 也不能验证真实 CP selector 效果。
6. 固件修改前必须清理 WBI；本 RAMFX MSC 载荷是临时内存注入，不等于固件刷写。

## 目录纪律

- `release/`：唯一正式包。
- `test/`：测试包与诊断包；`tests/`：离线测试源码。不要用诊断包替代正式包验收。
- `modules/`：现役源码。
- `docs/`：稳定结论和验收记录。
- `experiments/`、`probes/`：历史/实验材料，不参与正式构建。
- 不在 `ramfx/` 顶层堆放新的 zip、real-camera、backup 或重复构建目录。
