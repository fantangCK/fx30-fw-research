# RAMFX FX30 6.01 正式测试版本

正式版不包含 Diagnostics、ADC14 Test、Sensor Trace 菜单。

RAW 联动规则：
- `Uncompressed` → 内存中强制 ADC14/A000
- `Lossless` → 内存中强制 ADC14/A000
- `Compressed` → 恢复原厂 Stock/A100

该目录由 `ramfx/build-package.sh` 生成。
