# RAMFX v1.0.9 · FX30 6.01

相机侧 RAMFX payload v1.0.9。仅适用于 ILME-FX30 固件 6.01；RAM-only 临时加载，非索尼官方固件，不写 AP/CP 固件。拔电池冷启动会移除 RAMFX，但用户在原厂菜单中保留的设置需单独核对。

## 相对 1.0.7 payload 的变更

- **4K OG+PB 开放 scoped HS50 4:2:2 路径**：仅在 PAL、XAVC HS 4K、50p、Proxy Off 同时成立时，重排既有编码器内存块并保留原厂 **200M 4:2:2 10bit** 与 **100M 4:2:2 10bit**。实现解除的是原厂画质档屏蔽，不创建模拟画质选项。
- 保护边界不变：NTSC、非 50p、Proxy On、非 XAVC HS 4K、5.7K OG 与 HS 23.98p 不启用该 4:2:2 路由；HS 23.98p 仍限制 4:2:0。Proxy 只能由用户预先设为 Off，RAMFX 不代改或持久化 Proxy。
- 质量切换使用原生 setter 的严格前置、双读、回读和有限回滚；读回不明时置 `Restart Required`，混合/foreign 状态拒绝覆盖。OG/PB 仍是显式多阶段事务，不做后台盲目重放。
- **HD OS 生效时机修复**：启用 HD OS 必须在 Still 模式、进入 Movie 前应用；Movie 中启用会提示 `Switch to Still`。CP 补丁字节不变，避免“菜单显示激活但录像仍是普通 1080p”的旧执行路径问题。
- 正式包不包含 Diagnostics 菜单、Still Fan、ADC14/Sensor 实验项；`RAMFX_OG4_HS422_LAB` 仅为兼容既有测试而保留的编译开关名称，正式包由 `build-package.sh` 固定启用该 scoped 路由。

## 本构建核验

- HS50 host fixture：路由、五档质量表、Proxy/region/rate 拒绝、原生 guard、事务回滚、Reset 布局识别和帧率门控通过。
- AArch64 production 交叉构建通过；最高 GLIBC 符号 `GLIBC_2.17`；未包含 `Diagnostics`、`Still Fan` 或 `HS50 Lab` 菜单字符串。
- 分片 61440 / 61440 / 31640 字节，manifest、重组、trigger 内嵌 module SHA-256 与 chunked dry-run 核验通过。

RAMFX menu SHA-256: `0101b10a874f8670a75be8abfb3459c61de30b0090a3b41dfefd2e32e373472a`

RAMFX trigger SHA-256: `e4b7476695758abd21558d8aeff81f5c949df431482db2fd9b59c14d16f798c8`

## 未完成验收与使用边界

- 本构建只完成 host/offline 核验。**200M/100M 4:2:2 真机录制、机内回放、颜色/码流元数据、电源键 suspend/resume、WBI 暖启动与拔电池冷启动恢复仍未验收**；纳入正式包只表示默认 payload 开放该路径，不表示这些场景已合格。
- HD OS Still 前置修复同样待真机出片对照。验收必须比较实际文件，不得只看 RAMFX 菜单或 CP 写回。
- 换包前用原包回 Standard 并核对 stock；不要叠加 Pilot 或另一份 RAMFX。读回不符、降档、混合状态或恢复失败时停止写入，保留日志，正常关机后拔电池冷启动。

---

## 1.0.7 payload 历史行为说明

自 1.0.5 的变更：

- **ADC14 不再强行修改 Drive Mode**：Lossless/Uncompressed + RAW 输出时无论 Single 还是 Burst 都以 A000 为目标；Compressed/非 RAW 路径恢复 Stock。RAMFX 不修改用户 Drive Mode。
- **HS200M 暖重启 watchdog**：按 RAMFX 中保存的 45M/200M 选择复查六块 class-35 率控；用户切回 45M 后不会被强行重写为 200M。
- **Creative Look 暖重启 watchdog**：live probe 后只在完整已知状态下幂等恢复，mixed/foreign 状态拒绝写。
- **HS Rung 菜单可用性加固**：`Recording` 页直接显示 `HS Rung: 200M/45M`，首行 Toggle 可切换。
- 1.0.4 已撤除 5.7K 回放埋雷；5.7K OG 激活期不要进回放。
- 1.0.7 已真机验收 ADC14/Drive Mode、Creative Look、HS200M 与 HS Rung；这些结论不覆盖本版新增 HS50 4:2:2 或 HD OS Still 前置修复。

1.0.7 旧哈希：menu `2824bea550a8dc330114ced43b51e6c762046c1118bef3bd79bef86fcdd27320`，trigger `a6c3611f9cc2f5391e9b135b16e699f66130acbe76c2a6cca6fd868addf3e546`。
