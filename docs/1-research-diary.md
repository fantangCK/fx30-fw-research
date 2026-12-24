# 1 — 研究日记与 Codex 会话索引

> 本文按 Git 记录、仓库证据和 Codex 对话标题重建研究过程。日期使用仓库提交日期；对话摘要只记录已经在本项目中留下代码、日志或文档证据的内容，不把未验证的推测写成结论。

## 0. 研究范围与证据规则

本项目目标是对 Sony ILME-FX30 6.01 固件进行逆向、QEMU 全系统模拟、菜单补丁、PDT 真机注入和 RAW/ADC 取证。结论分为：

- **已验证**：有 QEMU 帧、日志、样片、字节审计或可复现实验。
- **有条件成立**：静态路径或离线数据支持，但还缺真机/曝光链闭环。
- **未完成**：只记录路线、失败原因和下一步，不宣称支持。

## 1. 时间线（从最早研究开始）

### 2026-05：固件工具链与 PDT 起步

- 建立 lossless RAW 研究计划和 PDT 写入/恢复流程。
- 研究 6.01 固件的产品列、菜单边界、开放固件注入行为和连拍注入报告。
- 将 Python 入口、虚拟环境启动、BK4 检查、驱动卸载和确认提示整理成工具链。
- 形成第一条红线：固件写入前必须保留原始快照，任何未经验证的模式都只能标记为实验项。

### 2026-12-07：QEMU 基础模拟

- 完成 FX30 QEMU WSL2 模拟验证套件和部署文档。
- QEMU 成为菜单和运行时路径的主要验证环境，但不替代真机出片验证。

### 2026-08：RAW 菜单补丁与 14-bit 调查

- 连拍对照、RAW 搜索和 14-bit 调查记录进入文档。
- 发现 RAW 文件类型菜单需要同时覆盖 `0x387`、`0x38d`、`0x393` 三个互斥槽位。
- 完成 v2 三槽 15 字节补丁；QEMU 验证菜单行、三选项和 Lossless 选中链。
- 明确：QEMU 菜单通过不等于真实 RAW 编码已经通过。

### 2026-12-09：PDT 真机闭环与 Pilot 路线实验

- 记录 PDT 注入无损 RAW 方案和 Oracle 实验。
- 真机验证单字节 `0x913a` 从 `05` 到 `01` 可写入并产生无损 RAW 结果；同时保留未压缩 RAW 为实验项。
- 进行 Pilot 框架加载、SD 卡运行时补丁、JSON 格式、模块初始化、键注入和多轮 bisect。
- 结论逐渐收敛：模块初始化、启动时序、文件读取和输入白名单必须分开验证，不能把一次菜单现象解释成完整框架成功。

### 2026-10：QEMU/Pilot 集成与稳定性

- 验证 FX30 子菜单端到端路径，整理集成路线。
- 发现长时间崩溃的表面现象来自 guest 内核内存破坏，而不是简单的 QEMU 宿主 OOM。

### 2026-11：slab 崩溃根因与节能黑屏

- 通过有界 watchpoint 定位 `active 6→7` 异常写入到 stream2 mmap → `vm_insert_page`/`get_page` 的 guest CPU 引用计数路径。
- 最终根因是 initrd 位于 `0x440000000`，与 `memrsv ... :uc`/stream2 缓冲区重叠；`free_initrd_mem` 释放后造成双重所有权。
- 修复 QEMU 布局：`INITRD_ADDR=0x500100000`、`DDR_BYTES=0x200000000`；stock 对照从约 26 秒崩溃变为 492 秒以上无异常。
- 破译空闲黑屏：原厂节能计时触发 `grm::CmdFillrect::stage1()` 全幅黑填充，不是 RAMFB/GPE flush 故障。

### 2026-12：网页控制台、触控与 ADC 研究

- 增加 Web 控制台和触控支持，默认 QEMU 使用 `-display none` 加网页控制，避免 WSLg 成为实验依赖。
- 开始系统整理 ADC/RAW 位深、Bayer 量化和 FX30 CP 模式证据。
- 建立 ramfx 与 pilot 的隔离纪律：两条线不共享构建入口，不互相修改源码。

### 2026-12-13：RAMFX 运行时菜单、网页交互和真机 ADC 辅助

- 优化 QEMU 响应速度和 RAMFX 录制控制，捕获 UI stall，归档运行时菜单证据。
- 增加 ADC14 一次性 USB 辅助测试和真机 probe 验证。
- 完成版本交接/快速验收文档，明确发布包、测试包和历史产物边界。

### 2026-12-14：CP RAW14 静态分析

- 对 FX30 6.01 CP 路径进行 `0xa000` 接收位宽、RAW 缓冲和标签分层分析。
- 结论保持克制：数据可能保留 14-bit 级别信息，但仍需把真实曝光、模式选择、接收格式和首个 Bayer 缓冲对齐。

### 2026-12-23：ARW 样片与正式文档收敛

- 分析 23 个 FX30 ARW：全部为 Sony Lossless JPEG RAW，像素负载呈 14-bit 量化表现；标签分为 14 和 12 两组。
- 这支持“标签不等于采样位深”，但不能单独证明 ADC 核心必然使用 14-bit。
- 整理 tested-content index、ADC14 A000 验证、RAW 切换、RAMFX 构建和正式发布包。

## 2. Codex 对话历史（已检索到的本项目会话）

以下按会话发生顺序归档对话主题。对话本身是过程资料；最终结论以本目录的证据文档和 Git 提交为准。

| 日期 | 会话主题 | 研究产出/对应文档 |
|---|---|---|
| 2026-05 | PDT、Lossless RAW、固件菜单工具链、Open Gate | `2-open-gate.md`、`3-pdt.md` |
| 2026-12-07 | FX30 QEMU WSL2 模拟验证套件 | `5-qemu.md` |
| 2026-08 | RAW 菜单补丁 v2、连拍与 14-bit 调查 | `4-raw-adc.md`、`6-raw-menu-patch.md` |
| 2026-12-09 | PDT Oracle、真机 Lossless、Pilot 加载与 SHX | `3-pdt.md`、QEMU/Pilot Git 记录 |
| 2026-10 | Pilot 子菜单端到端与集成路线 | `12-ramfx-maintenance.md`、Git 记录 |
| 2026-11 | slab 根因、initrd/memrsv、节能黑屏 | `5-qemu.md` |
| 2026-12 | Web/触控、RAMFX/Pilot 隔离、ADC 研究 | `5-qemu.md`、`4-raw-adc.md` |
| 2026-12-13 | RAMFX 菜单、UI stall、ADC14 helper、版本验收 | `8-adc14-real-camera-guide.md`、`12-ramfx-maintenance.md`、`14-version-validation.md` |
| 2026-12-14 | CP RAW14 静态分析 | `9-fx30-cp-raw14-static.md` |
| 2026-12-23 | ARW 样片分析、ADC14 A000、正式发布包 | `10-arw14-analysis-2026-12-23.md`、`13-tested-content-index.md` |
| 2026-12-24 | 文档编号、总览和研究日记重建 | 本文与 `0-overview.md` |

## 3. 仍未完成

1. 动态订阅表：通过 `SetEventKeyList` 记录真实键表，使 MODE 等任意键可用。
2. `Backup_sync_all` 持久化链路：参数和语言跨重启保存。
3. `vpool_alloc` 渲染停顿根治。
4. 节能黑屏后的唤醒/恢复显示路径。
5. RAW/ADC：将 A000/A100、菜单状态、真实曝光、CP 接收位宽、首个 Bayer 缓冲和最终 ARW 一一对应。
6. 真机无压缩 RAW 和固件修改后的 WBI 清理/冷启动/出片验收。
7. OG+Proxy 1920×1280（3:2）：proxy 在 OG 下仍输出纵向压扁的 16:9。四阶段取证计划见
   `ramfx/docs/ramfx-history.md` 末节——QEMU 无 CP 执行能力，CP 侧取证必须真机；
   阶段 0（离线枚举 av-cam proxy profile 表，判定 3:2 描述符是否存在）先行。

## 4. 关键经验

- 每次 QEMU 实验前完整重启 WSL；QEMU 只走网页注入链。
- 固件解包、打包、UI 编译必须在 WSL 原生 ext4，不在 `/mnt/e` 构建。
- 真机部署前必须清理 WBI；QEMU 菜单验证不等于真机出片验证。
- 记录失败路径与证据边界，避免把静态 disassembly、标签位宽或菜单状态直接写成传感器 ADC 结论。





### 2026-12-24：RAMFX 正式分包构建确认

- 在 WSL Ubuntu 原生 ext4 `/root/ramfx-src` 中运行 `build-package.sh` 成功。
- 正式包目录：`/root/ramfx-build/formal`。
- 分包产物齐全：`ramfx-menu.so`、`ramfx-00.part`、`ramfx-01.part`、`ramfx-02.part`、`ramfx-trigger.so`、`manifest.json` 及 SHA256 文件。
- 主模块 `ramfx-menu.so`：125432 bytes，SHA256 为 `e578d695e276dbb816c964e00d57ef0cd068fd0bb5fa1e72b354c3baec2ad4da`。
- 触发器 SHA256 为 `6d4d0a58a675260586d8825bf637241f04216d6b34da6adf2746ca8d016c42c2`；触发器内含主模块 SHA256，分包完整性检查通过。
- 最高 GLIBC 版本为 `GLIBC_2.17`，满足 FX30 6.01 目标限制。
- High ISO NR 已进入正式分包。当前状态：**WSL 编译与分包已验证；QEMU 回归、真机部署和实际出片仍未验收**。

## 2026-12-24：fx30.py 正式预编译包更新

- 已将 WSL 正式分包同步到 `ramfx/release/fx30-6.01-ramfx-formal/`，该目录即 `fx30.py` 默认使用的 `FORMAL_RAMFX_PACKAGE`。
- 已更新 `ramfx-menu.so`、`ramfx-trigger.so`、SHA256 文件及 `ramfx-parts/` 分片清单。
- High ISO NR 已包含在该预编译模块中：High / Normal / Low / Off。
- 已执行 `python fx30.py load-ramfx-chunked --dry-run`，分片加载流程通过，模拟加载 1 次，残留 service 文件为 0。

## 2026-12-24：OG + Proxy 1920×1280（3:2）实验结论与移除

目标：OG（4K 3840×2560 / 5.7K）下让 Proxy 录像由 1920×1080（16:9，纵向压缩）变为 1920×1280（3:2），Stock+Proxy 保持 1920×1080。仅改 ramfx，不改 pilot。

- **候选注入**：`og-proxy-cp.c` 用与 4K OG 相同的 DMA 事务改 CP `0x155d440` 这条 64B 行内 entry11(`0x155d466`)/entry13(`0x155d476`) 的高度 `0x0438`→`0x0500`，宽与 mem id 不动；entry7 为 OG marker 门控，整行读回校验，失败回滚。
- **提交时机修正**：OG profile 选择阶段只做“已准备、待切 Movie”，不再立即改 CP；新增 `ramfx_proxy_hd_sync()`，只有 `ramfx_og_mode()` 到 4K/5.7K（Movie 管线成立）才提交，4K OG+PB / 5.7K 行在 Movie 内每次点击重试；菜单不再因 Proxy 状态读取失败阻断 OG；成功只在整行读回 1280 后显示 `OG ready: Proxy-HD 1920x1280`。
- **真机结果**：OG+PB 行可选，但 Proxy 录像仍是 1920×1080；后续操作显示 `Check Proxy`。
- **静态定位 `Check Proxy`**：`0x1de976c` 只是加锁后 `ldr` 直读 Proxy 设置单元（`adrp 0x8220000 + 0xfe<<12 + 0x344` → `0x831e884`），返回原值；代码中原生 OG profile 与 `puremem` 均以 `==1` 判定 Proxy 开启。`record_notice()` 会把含 `Proxy` 的其他原因（如 `hs-profile` 的 `Use NTSC Movie, Proxy Off`）改写成 `Check Proxy`，因此该提示来自原生前置条件而非 Proxy-HD 补丁本身。
- **结论**（沿用同日静态调查）：CP 尺寸表中 1920×1080 条目与 HD 主记录共用，不存在只服务 Proxy 的独立 geometry site；Proxy 几何是「CP Proxy 格式消息 + av-cam Proxy profile + libmpr SetProxyReadyParam」三段运行期数据链，没有可安全 guard/回读/回滚的单点静态补丁。未取得 1920×1280 出片证据。
- **决定**：移除 OG+Proxy HD 实验（`og-proxy-cp.c`、`og-proxy-sites.h`、`OG-PROXY-EXPERIMENT.md`、`test-og-proxy.c` 及菜单/构建接线），保留已验证的 4K OG 主记录补丁与 High ISO NR。实验代码先提交留档，再做删除提交。
- 最后一次实验包的存档哈希（不随移除保留）：module 129536B `272defd7393627f4ff0e705e608984a057c4cb8f9c4e6e06b0792f01f3f7f63d`，trigger 11800B `af513601bf2c7acc8c509abc6ae43927f3b948ba27b699aadefbeca3113291e2`。

## 2026-12-24 晚：S16 guard 放行 + 4K OG 允许全部编码

- **S16**（Preview/Screen 计划）：把预置代码字节 guard 从硬门控改为「站点一致性优先」——先检查 30 个站点是否整组 stock/target，guard 不匹配但站点整组一致时日志 `guard overridden at page 0x…` 并继续；站点混合或异常仍拒绝写入。这样 XAVC HS / S-I 等编码引起的同页无关字节变化不再触发 `S16 guard mismatch`。
- **4K OG 全编码**：`quality_spec()` 在非 5.7K 场景返回 `count=0`，`profile()` 跳过质量枚举校验（4K OG 只改 CP 输出几何，与编码无关）；5.7K 仍要求 XAVC HS 4K、region 1、rate 1，提示改为 `5.7K needs XAVC HS 4K`。
- 新包：module `0e4c2b46…`（125432B）/ trigger `e3ff7961…`，prebuilt/fx30-6.01 已更新，离线 dry-run 通过，WSL 源码已同步。真机验证待做。
- **删除 OG 的 Proxy 前置检查**：4K OG 不再要求 `get(0x1de976c)==1`，`Turn proxy off first` 文案一并移除（该条件在 Proxy-HD 实验里被反转，与旧文案矛盾）。最终 prebuilt：module `79728e9a…`（129528B）/ trigger `276de53c…`，校验与 dry-run 通过。
- **删除编码 HS/S/S-I 限制**：`mode_block`/`playback_record_ok` 不再要求 XAVC S 4K（format 7）；`quality_spec` 对任意编码返回 `count=0`（仅 XAVC S 4K 与 region 1 的 HS 50p 保留质量表），`-73`、`Use XAVC S` 等文案移除。prebuilt：module `a2b5acd0…`（125432B）/ trigger `799f4676…`。
- **HD OS 也放开 + HS 提示修复**：`os.c`、`mode_block` slot 3 去掉 `format!=8` 限制（region/rate 仍查）。HS 4K “Check Settings” 实为 `-75` 质量表不匹配被归一化，现 HS 不再设质量表，`-75` 改为 `OG: select quality`，`record_notice` 对 `OG ` 开头原因保留原文。最终 prebuilt：module `27f7e5fa…`（129536B）/ trigger `98d4c5c5…`。
- **HS 会重启，只拦 4K OG**：真机 XAVC HS + 4K OG 触发重启，故 `profile()` 对 format 6 且非 5.7K 返回 `-77`，`mode_block` slot 1 同步拦截（`OG: HS unsupported`）；5.7K OG 仍依赖 HS。prebuilt：module `943eedaf…`（125440B）/ trigger `57434779…`。
- **High ISO NR 已删除**：按用户要求移除 `iso-nr.c` 及菜单/声明接线，之后版本不再保留。prebuilt：module `12ef6dd4…`（129536B）/ trigger `4ef7a02d…`。
- **HS 4K 几何实验**：参考 `ogfile2560_hs_s_fx30_v2` 在 stock `libmpr.so` 上校验 6 个偏移，启用 HEVC comb 行5/行7 + HEVC MP4 轨高（`/proc/<pid>/mem` 写入，stock 字节 guard + 回读，失败整次回滚）。`-77` 与 slot 1 的 HS 拦截已移除；av-cam descriptor/profile 未改。prebuilt：module `94e9ba57…`（129584B）/ trigger `8b25e702…`。
- **HS 实验失败，功能不开放**：真机 HS + 4K OG 仍重启，证明只改 libmpr comb/MP4 轨高不够（av-cam 层仍在阻断）。按决定删除 `hs-geom.c` 与接线，恢复 `-77`（`OG: HS unsupported`）和 slot 1 拦截；回退后 module 与删 NR 版本逐字节相同 `12ef6dd4…`（129536B）/ trigger `4ef7a02d…`。
- **S / 5.7K 重启回归**：git 历史中唯一改 OG 写入策略的是 `b4e1775`（S16 guard 由硬门控改为“站点一致即绕过”），导致 guard 不符时仍写入非预期页面。已恢复硬 guard（`guard overridden` 计数 0），保留其余编码/HD OS/删 NR/HS 阻断改动。prebuilt：module `d7b315b1…`（129536B）/ trigger `3ab9ad73…`。
- **按 pilot 已验证规格收紧**：4K OG 仅 XAVC S 4K + NTSC 23.98p / PAL 25p / PAL 50p（NTSC 30p 移除，pilot 明确禁止）；HS 4K 仍阻断；HD OS 恢复 XAVC S HD 要求。数据层已含 `ogsq_fx30_v2` + `ogfile2560_hs_s_fx30_v2` + `ogfile50p_fx30_v1` 全部站点。prebuilt：module `a3a03cfd…`（125440B）/ trigger `84d808d4…`。
- **NTSC 29.97p 重新放行**：`ramfx_og_rate_ok` 恢复 region 0 的 rate 2；质量档沿用 25p/30p 表。pilot 未验证该编码路径，输出视为未验证。prebuilt：module `40a54376…` / trigger `282d34c4…`。
- **提示保真 + 4K 码率要求**：`record_notice` 豁免改为 `OG` 前缀，`-81` → `OG: stock recovery`，`-75` → `OG: 4K 100/150/200M`。30p 若仍显示 `OG: stock recovery`，即 CP 表无 30p 变体（pilot：30p 编码器未配置），需新抓数据。prebuilt：module `05f9318b…` / trigger `62eca332…`。
- **HS 4K 全帧率放行**：删除 `-77`，HS 不做质量校验，slot 1 允许 format 6/7；HS 4K 在 23.98/29.97/25/50p 可选，风险为录制即重启（重启丢补丁）。prebuilt：module `77b896dd…` / trigger `2f808992…`。
- **OG 编码门控改为分辨率类别**：slot 1 允许 6/7/10，拒绝 HD 编码并显示实际 id（`OG: fmt <id> not 4K`），用于区分编码读错与旧模块。prebuilt：module `6a6b14c7…` / trigger `e24922e9…`。
- **4K OG HS 码率自动归一到 4:2:0 10-bit**：开 4K OG 且编码为 XAVC HS 时，`ramfx_hs_quality_420` 按原生表把码率从 4:2:2 档落到 4:2:0 档（23.98p：100M/50M 兄弟档；50p：200M→150M、100M→75M），先做 stock 结构锚点校验、写完回读，失败回滚并提示 `OG: HS ...`；5.7K 保持原生路径。prebuilt：module `d513a533…`（125440B）/ trigger `11928395…`，真机未验证。
- **OG 激活期原生 HS 422 行禁用 + HS24 setter 拦截**：guard 新增 HS24 质量 setter hook（仅放行 17/24/27），并把 HS24/HS50 共四行 4:2:2 的行级 inhibition 回调（+0x78）在 OG 激活期改写为恒 1，原生菜单无法再选中 422，关 OG 恢复；锚点经 stock appFw.so 字节级核验。prebuilt：module `5334b7f7…`（129792B）/ trigger `70a6ae10…`，真机未验证。
