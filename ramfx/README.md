# RAMFX — FX30 6.01

正式版 RAMFX 临时菜单与 RAW/ADC14 联动模块。仅修改 `ramfx/`，不依赖 `pilot/`。

## 正式版行为

- `Uncompressed` / `Lossless` → ADC14 `A000/A000`
- `Compressed` → Stock `A000/A100`
- RAMFX 加载时自动按当前 RAW 模式同步，不需要再次点击 RAW 项
- 切回 Compressed 时同时恢复 CP 表和两个 selector 字节
- 重复选择当前 RAW 模式为幂等操作，不应出现 `RAW/ADC14 Unavailable`
- 正式版不包含 Diagnostics、ADC14 Test、Sensor Trace，也不含 Beta 标签
- Creative Look 启用 recovery：加载 RAMFX 前已有 Look 状态时，首次操作不应再出现 `Look Failed`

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

1. 先设置 `Lossless`，加载 RAMFX 后不重新点击；若相机以 RAW+Burst 启动，RAMFX 会先切到 Single，再确认 ADC14 为 `A000/A000`。
2. 切换 `Compressed`，确认恢复 `Stock A000/A100`。
3. 再切回 `Lossless` 或 `Uncompressed`，确认仍为 `A000/A000`。
4. 进行实际拍摄并检查 ARW；QEMU 只能验证菜单和内存路径，不能替代真机出片验证。
5. 固件修改前必须清理 WBI；本 RAMFX MSC 载荷是临时内存注入，不等于固件刷写。

## 目录纪律

- `release/`：唯一正式包。
- `test/`：测试包和诊断包，不得用于正式验收。
- `modules/`：现役源码。
- `docs/`：稳定结论和验收记录。
- `experiments/`、`probes/`：历史/实验材料，不参与正式构建。
- 不在 `ramfx/` 顶层堆放新的 zip、real-camera、backup 或重复构建目录。
