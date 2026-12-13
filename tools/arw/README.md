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

从根目录启动 `python fx30.py`，依次选择 **6 → 4** 进入 RAW 对照测试。第 **1** 项读取 PDT 格式，第 **2、3** 项分别为 Lossless 和 Uncompressed 的预览／写入，第 **4** 项恢复默认 Compressed。拍摄后选择 **5**，输入实测调光频率、Bayer 图像高度和条纹数据。每个换算输入留空可取消。实际模式 ID 以曝光提交记录为准。

`pwm_timing.py` 可单独运行。它只需要 Python 标准库，输出暗纹间距、行周期、有效图像首末行扫描时间，以及两套固件模式的标称时序对照。`--help` 列出三个输入方式。

- `--spacing` 输入平均暗纹间距。
- `--count` 与 `--first-row`、`--last-row` 一起使用时，按首末中心之间的完整周期换算。计数包括首尾。
- 只输入 `--count` 时，按全图计数粗估。

命令行需要用 `--hz` 提供频率，`--height` 默认采用 4168 行。条纹量测使用原始图像行号，屏幕标称频率可先用于筛查。确认时序前须核对实际调光频率及亮度曲线的主周期。

## 真机 RAW 与 ADC 时序对照

从 **6 → 4 → 6** 选择 Compressed、Lossless 或实验性的 Uncompressed。确认后通过现有 PDT 工具备份、写入和回读 RAW 格式。冷启动拍摄后，可继续输入实测暗纹。建议固定光源、ISO 和快门，先拍 Compressed，再拍 Lossless。RAW 菜单第 4 项恢复默认 Compressed。实际 CP 模式由原厂固件选择。

## FX30 CP 模式离线实验

RAW 对照测试菜单第 **7** 项可单独选择 `0xA000` 或 `0xA100`，也可选择带 Lossless 或 Uncompressed 标签的对照组合。输入 FX30 6.01 `cpapp-b.bin`，脚本校验已知 stock 或 Pilot 镜像哈希，在模拟 CP RAM 中运行模式选择，并显示索引、配置列和描述符变化。组合中的 RAW 格式是实验标签。传感器提交和实际曝光仍需真机取证。

此实验需要 `reference/fx30-qemu` 子模块及运行菜单的 Python 环境中安装 `unicorn==2.1.4`。菜单的 PDT 写入项独立保存 `0x913A2` 的 RAW 格式。
