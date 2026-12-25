# RAMFX v1.0.7 · FX30 6.01

APK: `ramfx-prebuilt-debug.apk`，versionCode 10（versionName 1.0.7）。仅用于 FX30 6.01，debug 签名，非索尼官方固件。**1.0.7 真机验收已通过。**

自 1.0.5 的变更：

- **ADC14 不再强行修改 Drive Mode**：移除 RAW+Burst 开机/选择时自动切 Single 的 workaround。Lossless/Uncompressed + RAW 输出时无论 Single 还是 Burst 都以 A000 为目标；只有 Compressed/非 RAW 路径恢复 Stock。RAMFX 不修改用户 Drive Mode，Drive Mode 变化后由事件同步 + watchdog 继续按当前 RAW 状态维护 A000。
- **新增 HS200M 暖重启 watchdog**：按 RAMFX 中保存的 45M/200M 选择复查六块 class-35 率控。电源键 suspend/resume 后若 av-cam 侧率控丢失或回 stock，自动幂等重放；已正确时只读/跳过，用户切回 45M 后不会被强行重写为 200M。重写、菜单切换、OG 激活和 watchdog 之间新增互斥，失败有退避， steady-state 不再每次写日志。
- **新增 Creative Look 暖重启 watchdog**：先只读 live probe index、stock grid 和七个 aux matrix，确认完整 stock/FL2/Fujifilm/Leica 状态后才 reconcile。若 CP 已回 stock 而 AP 侧 RAMFX 仍记得自定义 pack，会先收养 stock 为事务基准再重放目标 pack；已正确时不写，mixed/foreign 状态拒绝写。干净失败/回滚后保留用户目标以便重试；不完整未知事务仍不会盲目覆盖。
- **HS Rung 菜单可用性加固**：`Recording` 页直接显示 `HS Rung: 200M/45M`；子菜单首行变为 `Toggle: 当前模式`，即使真机菜单后续行不显示，也仍能切换。200M/45M 两个显式行仍保留并显示当前选中状态。
- HS200M/Creative Look 复查挂入 ADC14 同一驻留线程，CP 操作继续使用既有互斥，避免与 OG/ADC14/Creative Look 用户操作并发复用 DMA buffer。
- watchdog 开发准则已写入 `docs/12-ramfx-maintenance.md`：后续 RAMFX 新功能必须区分 AP/PDT 设置与 CP/av-cam RAM patch，评估 suspend/resume、WBI 暖启动和冷启动，不满足幂等/live-probe/安全门控的功能不得做盲目后台重放。

验证：Creative Look reconcile host fixture（stock/FL2/Fujifilm/Leica 精确识别、暖重置重放、幂等、恢复 stock、未知状态收养、事务失败保留目标、mixed/foreign/读失败拒绝写）通过；ADC watchdog cadence/resume/maintenance host 检查通过；ADC retry/raw-target/ADC14 bridge/ADC14 lab fixture 通过；production 与 legacy head camera 交叉构建通过，GLIBC 上限 2.17；正式包 chunked dry-run 通过；Android `testDebugUnitTest` 通过；debug APK 构建通过，APK Signature Scheme v2 验证通过。

**真机验收已通过**：

1. ADC14/Drive Mode：Lossless/Uncompressed 在 Single 与 Burst 下均为 `A000/A000`；Compressed 恢复 `Stock A000/A100`；RAMFX 不改动 Drive Mode；电源键暖重启后 Lossless/Uncompressed 自动恢复 A000。
2. Creative Look：Fujifilm/Leica/FL2 在电源键暖重启后自动恢复；mixed/foreign 状态不误写。
3. HS200M：200M 在电源键暖重启后保持，切回 45M 后不被 watchdog/OG 强行重写；码率实测符合对应档位。
4. HS Rung 菜单：父页状态与首行 Toggle 可用，45M/200M 切换验收通过。

边界：拔电池冷启动会移除 RAMFX，不属于 watchdog 可恢复场景。WBI 式重启是否完整保留 RAMFX/static 目标状态取决于快照内容；本 watchdog 主要覆盖已验证的电源键 suspend/resume（AP 内存保留、CP/av-cam 状态丢失）场景。QEMU 无真实 CP 执行能力，不能替代上述真机验收。

1.0.4 相对 1.0.3 的变更：

- **撤除 5.7K 回放埋雷**：1.0.3 的 create-ch 解码通道 id 破坏（pb57）真机实证无效——og57 激活期点任何视频依旧死机，崩溃不在解码通道分配。已完全移除，行为回到基线。
- ⚠ 操作纪律不变：**5.7K OG 激活期不要进回放**，电脑回看。

1.0.3 相对 1.0.2 的变更：

- 修复 OG 拍摄后关机重启：Video Mode 变为 Check 不可再选、Reset 报 Playback Failed。重启后 CP/av-cam 补丁字节可能保留而模块事务状态重置，现按 live 探测收养已命中 target 的 stage 后逆序恢复 stock，playback 残留按 stock/target 字节严格归一化，未知字节拒绝写入。
- 5.7K 补丁包移除两行未生效的 validator 行。（1.0.3 曾含回放埋雷，1.0.4 已撤除）
- 新增 HS 45M Rung 菜单项：将 HS 50p/59.94p 45M 4:2:0 升格为 200M 4:2:0 10bit（六块 class-35 码控改写为 200M donor 参数），可在 RAMFX Recording 菜单实时切换 200M/45M，开机自动应用。
- OG 录制加固：5.7K 恢复应用全部 libmpr 行（此前跳过 playback 行连带丢失 input-resolution 行导致录制重启相机）；OG 帧率收紧为 23.98p/25p（29.97p 真机录制即重启）；native guard 增加 HS24 quality 钩子、同值放行与 4:2:2 行屏蔽。
- HS 4K 码流门控修复：任意 4K codec 均视为可用并上报 format id。

RAMFX menu SHA-256: `2824bea550a8dc330114ced43b51e6c762046c1118bef3bd79bef86fcdd27320`

RAMFX trigger SHA-256: `a6c3611f9cc2f5391e9b135b16e699f66130acbe76c2a6cca6fd868addf3e546`

注：QEMU 无 CP 执行能力，不能模拟上述真机内存行为；1.0.7 上述项目以真机验收为准。
