# dumps/arw/14 ARW 分析（2026-12-23）

- 样本：23 个 ARW（DSC04424–DSC04446）
- 机型：ILME-FX30，固件 6.01
- 全部结构校验通过，全部 RAW 负载完整解码。

## 总结

这 23 个文件全部是 Sony Lossless JPEG RAW。像素负载分析全部达到 14-bit 量化表现：最低位非恒零、mod16 覆盖完整、gcd_diff=1；因此不是简单把 12-bit 标签改成 14-bit。

但是标签分成两组：前 16 个文件 BitsPerSample=14，后 7 个文件 BitsPerSample=12。后 7 个虽然标签仍为 12，但解码后的像素负载仍显示 14-bit 量化。这个结果强烈支持 A000/RAW 链已经让数据保留了 14-bit 级别信息，但仍不能单独证明传感器 ADC 核心一定以 14-bit 转换；还要结合拍摄组别、菜单状态和 A000/A100 对照。

## 文件结果

| 文件 | 标签位深 | 文件像素量化 | 解码 | 压缩 |
|---|---:|---:|---|---|
| DSC04424.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04425.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04426.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04427.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04428.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04429.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04430.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04431.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04432.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04433.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04434.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04435.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04436.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04437.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04438.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04439.ARW | 14 | 14 | 通过 | Lossless JPEG |
| DSC04440.ARW | 12 | 14 | 通过 | Lossless JPEG |
| DSC04441.ARW | 12 | 14 | 通过 | Lossless JPEG |
| DSC04442.ARW | 12 | 14 | 通过 | Lossless JPEG |
| DSC04443.ARW | 12 | 14 | 通过 | Lossless JPEG |
| DSC04444.ARW | 12 | 14 | 通过 | Lossless JPEG |
| DSC04445.ARW | 12 | 14 | 通过 | Lossless JPEG |
| DSC04446.ARW | 12 | 14 | 通过 | Lossless JPEG |

## 分组观察

- DSC04424–DSC04439：标签为 14，文件量化为 14。
- DSC04440–DSC04446：标签为 12，但文件量化仍为 14。
- 文件大小和时间分成多个拍摄段，需用原始拍摄顺序、RAW 类型和 A000/A100 菜单照片对应确认每一段。

## 结论等级

- **文件编码层面 14-bit：高置信度。**
- **A000 运行时路径生效：已有 Drive A000 / Index 25 真机证据。**
- **传感器 ADC 原始转换必然为 14-bit：尚未达到绝对证明。**
- **下一步：把 23 个 ARW 按拍摄段对应到 A000/A100、Lossless/Uncompressed，比较黑场低位分布、逐行条纹和有效位。