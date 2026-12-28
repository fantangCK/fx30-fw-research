# Sony ARW 验证工具

这些工具读取 ARW 中的 Bayer RAW 像素载荷，不读取内嵌预览。文件编码和量化证据不能单独证明传感器 ADC 位深。输入文件只读。

命令都从仓库根目录运行。

## 全量检查（默认）

先在 Windows PowerShell 中用 GCC 构建一次。生成的 exe 位于 `bin/`，不入库。无压缩 RAW 的全量扫描还需要运行 Python 环境中安装 NumPy。

```powershell
.\tools\arw\build_arw_verify_tools.ps1
python tools/arw_check.py dumps/arw
python tools/arw_check.py image.ARW --json
```

组件：

- `verify_arw_bitdepth.py`：按编码分发，输出全量像素直方图、精度和量化证据。
- `verify_arw2_libraw.py`：单独运行旧版 cRAW 检查；其 C 解码器实现 dcraw/LibRaw ARW2 算法，但不链接 LibRaw。
- `sony_arw_lossless_verify.c`：解码已支持的索尼无损 RAW tile 布局，并统计包括 padding 在内的全部样本。

全量检查支持旧的 1 字节/像素 cRAW、样本文件使用的索尼无损 tile 布局，以及 16-bit word 单 strip 无压缩 RAW。机器可读输出使用 `--json`。

## 快速抽样检查

只需要 Python，不启动原生解码器。不需要全量扫描时显式使用 `--quick`：

```powershell
python tools/arw_check.py --quick dumps/arw
```

## FX30 暗纹时序换算

`pwm_timing.py` 可单独运行（fx30.py 菜单入口已随 RAW 对照测试退役）。它只需要 Python 标准库，输出暗纹间距、行周期、有效图像首末行扫描时间，以及两套固件模式的标称时序对照。`--help` 列出三个输入方式。

- `--spacing` 输入平均暗纹间距。
- `--count` 与 `--first-row`、`--last-row` 一起使用时，按首末中心之间的完整周期换算。计数包括首尾。
- 只输入 `--count` 时，按全图计数粗估。

命令行需要用 `--hz` 提供频率，`--height` 默认采用 4168 行。条纹量测使用原始图像行号，屏幕标称频率可先用于筛查。确认时序前须核对实际调光频率及亮度曲线的主周期。

## 真机 RAW 与 ADC 时序对照（已退役）

原 fx30.py「RAW 对照测试」菜单（6 → 4）及其 PDT 写入、ADC14 helper、CP 离线预检入口已于 2026-12-28 删除：单独固化 RAW 路径不含 ADC14 联动。RAW 文件类型与位深由 RAMFX/Pilot 承担；本目录的 ARW 解码/位深验证工具仍用于核验其输出样片。

## FX30 CP 模式离线实验（已退役）

原菜单第 7 项调用的 `tools/fx30_cp_raw_mode.py` 已删除（git 历史可查）。
