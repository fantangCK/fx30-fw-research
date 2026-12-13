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

从根目录启动 `python fx30.py`，依次选择 **6 → 4** 进入 RAW 对照测试。菜单可读取 PDT、预览或写入 RAW 类型、恢复 Compressed。已设好 RAW 格式时可直接拍摄。拍摄后选择 **7**，输入测试时使用的调光频率、Bayer 图像高度和实测条纹数据。每一项留空可取消本次换算。

`pwm_timing.py` 可单独运行。它只需要 Python 标准库，输出暗纹间距、行周期、有效图像首末行扫描时间，以及两套固件模式的标称时序对照。`--help` 列出三个输入方式。

- `--spacing` 输入平均暗纹间距。
- `--count` 与 `--first-row`、`--last-row` 一起使用时，按首末中心之间的完整周期换算。计数包括首尾。
- 只输入 `--count` 时，按全图计数粗估。

命令行需要用 `--hz` 提供频率，`--height` 默认采用 4168 行。条纹量测使用原始图像行号，屏幕标称频率可先用于筛查。确认时序前须核对实际调光频率及亮度曲线的主周期。

## FX30 CP 模式离线实验

RAW 对照测试菜单第 **8、9** 项分别在本地模拟 CP RAM 中运行 `0xA000` 和 `0xA100` 的原始模式选择代码。输入自己的 FX30 6.01 `cpapp-b.bin`，脚本校验已知 stock 或 Pilot 镜像哈希，并显示索引、配置列和描述符变化。实验止于配置暂存，传感器提交和实际曝光仍需真机取证。

此实验需要 `reference/fx30-qemu` 子模块及运行菜单的 Python 环境中安装 `unicorn==2.1.4`。菜单的 PDT 写入项独立保存 `0x913A2` 的 RAW 格式。测试完可用第 6 项恢复默认 Compressed。

第 **10** 项选择一组 RAW + CP 对照参数，例如 Lossless + `0xA000`，随后用本地 CP 镜像执行所选模式的离线预检。真机联动仍待验证。实际对照时应保持同一 RAW 格式，逐帧核对原模式和候选模式的 CP 提交与接收字长。
