# RAMFX v1.0.4-prebuilt · pre-release · Sony ILME-FX30 6.01

APK: `ramfx-prebuilt-debug.apk`，versionCode 7（versionName 1.0.4）。仅用于 FX30 6.01，debug 签名，非索尼官方固件。**本版本为 pre-release。**

自 1.0.3 的变更：

- **撤除 5.7K 回放埋雷**：1.0.3 的 create-ch 解码通道 id 破坏（pb57）真机实证无效——og57 激活期点任何视频依旧死机，崩溃不在解码通道分配。已完全移除，行为回到基线。
- ⚠ 操作纪律不变：**5.7K OG 激活期不要进回放**，电脑回看。

1.0.3 相对 1.0.2 的变更：

- 修复 OG 拍摄后关机重启：Video Mode 变为 Check 不可再选、Reset 报 Playback Failed。重启后 CP/av-cam 补丁字节可能保留而模块事务状态重置，现按 live 探测收养已命中 target 的 stage 后逆序恢复 stock，playback 残留按 stock/target 字节严格归一化，未知字节拒绝写入。
- 5.7K 补丁包移除两行未生效的 validator 行。（1.0.3 曾含回放埋雷，1.0.4 已撤除）
- 新增 HS 45M Rung 菜单项：将 HS 50p/59.94p 45M 4:2:0 升格为 200M 4:2:0 10bit（六块 class-35 码控改写为 200M donor 参数），可在 RAMFX Recording 菜单实时切换 200M/45M，开机自动应用。
- OG 录制加固：5.7K 恢复应用全部 libmpr 行（此前跳过 playback 行连带丢失 input-resolution 行导致录制重启相机）；OG 帧率收紧为 23.98p/25p（29.97p 真机录制即重启）；native guard 增加 HS24 quality 钩子、同值放行与 4:2:2 行屏蔽。
- HS 4K 码流门控修复：任意 4K codec 均视为可用并上报 format id。

验证：Android 单元测试通过（含正式资源完整性/防篡改用例），host fixture 回归通过，包 dry-run 通过，APK v2 签名验证通过。

**仍需真机验收**：OG 拍摄后关机重启再 Reset——Video Mode 应恢复可选且不再报 Playback Failed；HS200M 实际录制码流。

RAMFX menu SHA-256: `d700a099fd4037458285435134c50093bab2bf1e00b2752336ee2b38a3f531f5`

RAMFX trigger SHA-256: `32294167cfd19e036daeafaf7861bbf2d8398ed63ba3f42aa415f809b92968c3`

注：QEMU 无 CP 执行能力，无法模拟上述真机内存行为；QEMU 回归和真机实际出片仍需单独验收。
