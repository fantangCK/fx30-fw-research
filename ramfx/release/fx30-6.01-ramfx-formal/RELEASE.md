# RAMFX v1.0.1-prebuilt · Sony ILME-FX30 6.01

APK: `ramfx-prebuilt-debug.apk`，versionCode 4。仅用于 FX30 6.01，debug 签名，非索尼官方固件。

- 修复 RAW + Burst 开机时 ADC14 不生效：检测到 Uncompressed/Lossless RAW 后，先通过原厂 Burst setter 切换为 Single，回读确认后再应用 ADC14 A000。
- 加载阶段首次同步失败最多重试 3 次，每次间隔 250ms；写入或回读失败不盲目重复写入。
- RAW Type 手动切换仍会立即同步并校验；不再启动后台 RAW 轮询线程。
- 4K OG 59.94p 保持禁用；4K OG NTSC 23.98/29.97p、PAL 25/50p；5.7K 限制 30p 及以下；HD OS 独立保留原有开放范围。
- APK 包含正式 RAMFX 模块和 MSC 分片资源。

验证：Android 单元测试通过，MSC 自检通过，APK v2 签名验证通过。RAW+Burst 自动切 Single 需要在真机上验证。

APK SHA-256: `b66a07188398c463773505f32f073b25e79ea05260ef938a5622cd5d52e3c16d`

