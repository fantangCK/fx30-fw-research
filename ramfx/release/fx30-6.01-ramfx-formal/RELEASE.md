# RAMFX v1.0.7 · FX30 6.01

APK: `ramfx-prebuilt-debug.apk`，versionCode 12（versionName 1.0.7）。仅用于 FX30 6.01，debug 签名，非索尼官方固件。**这是 1.0.7 覆盖发布：相机侧 RAMFX payload 与已验收 1.0.7 完全相同；本次只更新 Android 安装器，加入应用内更新。versionCode 12 仅用于让 Android 将覆盖版识别为更新包，版本名称保持 1.0.7。**

本次覆盖新增：

- **新增“获取更新 / Check updates”**：通过 GitHub Releases 检查最新版本，显示当前版本、远端 tag、资产大小与 release notes，并允许下载最新包。
- **使用 GitHub SDK**：release 元数据通过 hub4j `org.kohsuke:github-api:1.330` 获取，传输层显式使用 OkHttp connector，避免依赖 Android 不支持的 Java `HttpClient`；仓库为 `fantangCK/fx30-fw-research`。
- **不依赖固定资产名**：自动发现 `.apk` / APK content-type 资产；只有一个 APK 时无论是否改名都可直接使用，多个 APK 时弹出列表由用户选择。checksum 资产也不要求必须是 `SHA256SUMS.txt`，支持常见 `sha256`/`checksum`/`.sha256` 命名与 GNU/BSD checksum 行格式。
- **GitHub API 限流兜底**：仍优先使用 GitHub SDK；遇到匿名 API rate limit/403 时，自动改用 GitHub Release 网页重定向与 `expanded_assets` 页面解析资产，不再依赖 API 配额。网页资产中的 `sha256:` digest 会优先用于校验，缺失时才读取 checksum 文件。
- **下载完整性与安装链**：下载时显示进度，写入临时 `.part` 后替换；强制匹配 SHA-256，失败不启动安装。校验通过后经 `FileProvider` 打开系统安装器，并按 Android 8+ 要求引导“安装未知来源应用”权限；权限流程状态会保留，返回应用后可继续安装。
- 版本名称保持 1.0.7；versionCode 提升为 12；新增 `INTERNET` 与 `REQUEST_INSTALL_PACKAGES` 权限。

验证：Android 20 项本地单元测试通过（版本比较、单/多 APK 资产选择、改名资产、content-type 识别、checksum 资产选择、GNU/BSD/single-hash checksum 解析、路径清理、HTTP 下载与 SHA-256、限流识别、网页资产/正文解析）；hub4j SDK 实连 GitHub latest release 通过；无 API 的 GitHub 网页 fallback 实连解析通过；真实 GitHub APK 资产 HTTPS 下载 + checksum 校验 smoke test 通过；debug APK 构建通过；APK Signature Scheme v2 验证通过。

APK SHA-256: `e7f420a0ff5fdc9d2ccc6975ed8ff363b496924f925ad8ad39af8489e9356f52`

升级说明：旧 1.0.7 及更早版本本身没有“获取更新”入口，首次仍需手动安装此覆盖版；之后即可从应用内检查并下载后续 GitHub Release。GitHub Release 必须上传一个可安装 `.apk` 资产及对应 SHA-256 checksum 资产，应用内更新链才能完成校验。

---

## 1.0.7 payload 行为说明（仍适用于本版）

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
