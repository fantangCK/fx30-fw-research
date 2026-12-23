# RAMFX v1.0.1-pre2 · Sony ILME-FX30 6.01

Android 安装包：`ramfx-pre2-debug.apk`（debug 签名，versionCode 2）。仅用于 FX30 6.01。此版本为预发布，非索尼官方固件。

- 修正 NTSC / PAL 的 L5 表选择，恢复时沿用启用时的制式。4K OG 保留 PB_EXACT。
- XAVC S 4K OG：NTSC 23.98/29.97p，PAL 25/50p。59.94p OG 曾出现重启，已禁用，未绕过保护机制。
- 5.7K OG：NTSC 23.98/29.97p，PAL 25p。HD OS 独立支持 NTSC 23.98/29.97/59.94p、PAL 25/50p。以上均为菜单允许范围，不代表各档均已实拍验证。
- RAW ADC：加载时若 RAW 可用则同步一次，在 RAMFX 选择 RAW Type 时重新同步并校验，不启动后台轮询。仅单张且包含 RAW 输出的未压缩/无损格式请求 A000，不代表已验证实际 ADC 位深。
- APK 不含 MSC 刷新诊断入口。已通过离线测试与打包校验，尚未完成本版 APK 到相机的端到端实拍验证。此前用户反馈 23.98p 可用；29.97p 和其他扩展组合仍需验证。请先备份素材，避免用于重要拍摄。OG 应在 Still 模式下启用，关闭 Proxy 和 S&Q；避免机内回放 OG 素材。

APK SHA-256: `24f4d7adbfd85b175632dc028814e1a42aff9a2e3a6b074afc96df94ab0076eb`
