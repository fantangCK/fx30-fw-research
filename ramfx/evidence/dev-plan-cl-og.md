# CL 滤镜 + OG/超采 开发计划（2026-12-11 侦察后修订）

> **所有权冻结说明（2026-12-12）**：本文是 CL+OG 联合侦察时期的历史工作文件。
> 现行边界：CL/ramfx 原生菜单归 `ramfx/`；OG/超采/Pilot 模块归 `pilot/`。
> 本文只作证据档案，不再作为跨线任务所有权依据。OG host 工具已迁至 `pilot/tools/`。

## 颠覆性发现：上游 Pilot 已实现 a6700 版全部三种视频模式

`pilot/upstream/modules/video_modes/`（Himpq/Pilot，a6700 fw2.00 真机验证）：

| 模式 | a6700 实现 | 对应用户需求 |
|---|---|---|
| 2K OpenGate | HD 24-60p 档输出 1920×1280 3:2 | （附赠） |
| 6K 420 | XAVC HS 4K 档输出 5760×3240 | — |
| **1080p (6K OS)** | HD 档 5952×3348 全读出超采 | **1080 超采** ✓ |
| **4K OpenGate** | 3840×2560 | **4K OG** ✓ |
| **5.76K OpenGate** | 5760×3840 | **"全分辨率 OG"最接近的已验证形态** ✓ |

注意：6192×4128 全传感器录像在任何项目里都未实现（连续读出未证明）。
上游 models.json 已注册 fx30 目标；`targets/fx30/`（ap hook + cp/uipc_v4 hook）已存在。
**任务性质 = 把 a6700 video_modes 移植到 FX30 6.01**，不是从零发明。

## Pilot CP 访问架构（与 wildcard 完全不同）

- Pilot 在 CP 固件里注入 patch handler（`targets/fx30/cp/uipc_v4/hook.S` + `patch_handler.c`），
  挂钩 UIPC 消息处理，AP 发 0x7E 批帧 → CP 侧自己执行带旧值校验+读回验证的写入
- FX30 CP 内存地图已验证：EXEC 0x128000-0x1134000 / DATA 0x1136000-0x167CE74
- 状态回执槽 0xB79A20；cp_mem API 对模块透明
- 对比：wildcard 用 sen_dma AP 侧直读直写。**两条路都要求 CP 在运行**

## QEMU 的硬边界（已实证）

- 上游 fx30-qemu 文档明确：raw CP 不在当前 QEMU 执行；CMOS→encode→MPR/Fsys 链未连通
- cp-probe 9 轮测试：两次扫完 52MB 全零可读，七次在 0x1c0000 后停更（疑挂起或日志丢失）
  → sen_dma 在 QEMU 不通，与文档一致。**停止在 QEMU 迭代 cp-probe**
- QEMU 能验收的：菜单 UI、AP 侧补丁机制、只读状态路径（"CP unreadable" 显示）
- **一切 CP 效果（CL 色彩、OG 录像、超采）只能真机验收**

## FX30 已验证资产汇总

1. fx30-open-gate-test kit v2：**4K OG 已在真机录制成功**（3840×2560, XAVC S 24p/25p）
   - 传感器寄存器矩阵 0x1038d1c（154 行，cpapp-b.bin 内）
   - 窗口 5952×3968 从 row 94；record/packer 结构同 A7 IV
   - XAVC HS 4:2:2 有起录重启问题（未解）
   - 5.7K (5760×3840) 已构建未上机
2. pilot/modules/opengate：输出表 CP VA 0x155d43c（DATA 区内）只读探针已写好
3. pilot/modules/oversample：1080 超采方向的手工补丁（CP EXEC 区代码补丁 0xa7c2b8/0x46bd9c），实验性
4. CL：矩阵表运行时形态已从 QEMU 内存扫到（工具 ramfx/scan-cp-matrices.py 两分钟可复现）

## 开发顺序（修订）

### OG/超采线（优先级高——a6700 版已存在，移植是机械工作为主）

1. **V1: FX30 DRVREC 静态分析**（离线，纯静态）
   - 在 cpapp-b.bin 明文区定位 DRVREC 记录阵列（对照 a6700 表结构：
     记录间距/索引 10/11 = HD 档，几何字段 5952×3348 等）
   - 建立 文件偏移 ↔ CP VA 映射（DATA 区基址 0x1136000 锚定）
   - 产出：FX30 stock DRVREC 转储 + 对照表
2. **V2: 4K OG 表移植**（离线）
   - 以 fx30-open-gate-test 的真机验证数据为基准（它已解决传感器窗口/输出表）
   - 生成 video_modes 格式的 FX30 4K OG 表（va/len/stock/patch 四元组）
3. **V3: 1080 超采 + 5.76K 表**（离线，参考 a6700 cp_1080p_os_tables.h 语义）
4. **V4: 模块适配** — video_mode_patches.c 的 AP/AVCAM 侧地址换 FX30 值
   （FX30 av-cam 与 FX3 同构，og-kit 有偏移映射）
5. **V5: 真机验证**（用户参与，USB RAM-only kit 方式，遵守 reference/fx30-open-gate-test/AGENTS.md 红线）

### CL 滤镜线

1. **C1: 运行时复合引擎离线验证**（纯 PC 可测）
   - wildcard T 配方 + 已提取的 FX30 矩阵数据 → 宿主侧复合正确性测试
2. **C2: CP 写通道抉择**：Pilot cp_mem（需 CP patch handler 部署）vs sen_dma（wildcard 式）
   —— 取决于真机部署形态，与 OG 线共用基础设施，建议走 Pilot cp_mem
3. **C3: 描述符/pmap 逆向**（需要真机 CP 内存 dump，CP VA 直读）
4. **C4: 菜单接入**（原厂颜色/色调页，QEMU 可验 UI）

### 共同前提

- 真机测试纪律：RAM-only、电池拔出即复原、先只读 dump 再写入、旧值校验
- QEMU 仅用于菜单与 AP 侧逻辑回归

## V1 进展（2026-12-11 本轮实测）

### 已证实：文件偏移 = CP VA（静态映像区）

cpapp-b.bin 明文区内的指针（如 0xba9160、0x8238af）直接以自身文件偏移为值，
且解析到有效结构（命令表/派发表，代码指针落在 EXEC 区 0x128000-0x1134000 内）。
**静态表：file offset == CP VA**。DATA 区（0x1136000+）是运行时才存在的 RAM。

### 输出尺寸模板表已定位：cpapp-b.bin 0xb5c8c0 起

- 记录 stride 0x2c，字节 8-11 是 u16le 尺寸对（`00 0f 70 08` = 3840×2160）
- 与 pilot opengate 探针的运行时输出表字节格式完全吻合
  （运行时副本在 CP DATA VA 0x155d43c —— 静态模板→运行时拷贝的关系）
- byte16 是模式索引（01/03/04），记录内含三个子表指针（如 0xba9160 命令表、
  0xbaa960 参数表、0xbac160 派发表）
- `00 10 70 08` 变体 = 4096×2160（FX30 的 DCI 4K 档）
- 尺寸值 0x5a0=1440 / 0x4ec=1260 / 0xb4=180 / 0x21c=540 等待解

### 下一步（V1 收尾）

1. 完整转储 0xb5c8c0 表区，按 byte16 索引归类，建立模式索引→输出几何对照
2. 对照 fx30-open-gate-test 的真机验证值（5952×3968 row94、输出表 og bytes），
   定位需要改写的精确记录
3. 找 DRVREC 主阵列（a6700 idx10/11 对应物）：搜 5952/3348 (0x1740/0xd14) 密集区

## V2 进展（2026-12-11 第二轮）

### 坐标系破案（关键）

- fx30-open-gate-test kit 的地址 = **真机 CP VA**（真机验证过的坐标系）
- QEMU workspace 的 cpapp-b.bin（fc4cda0e）是**重打包版**，明文区整体下移 0x108000；
  原始 cpapp-b.bin（2877ba56，即 kit 的 artifact_sha256）才是相机真身
- kit 9 个静态补丁点在 QEMU 副本的 -0x108000 处全部 64 字节前缀+全长匹配 ——
  设计数据本身验证无误
- 推论：早前"文件偏移=CP VA"的证明在**各自坐标系内**都成立；真机工作一律用 kit 坐标

### 已交付：pilot/modules/videomodes/

- `gen_fx30_og_tables.py`：把 kit 真机验证设计（ogsq_fx30_v2 + outsz2560）转成
  Pilot 风格 {va,len,stock,patch} 四元组 C 头文件，自带 stock 字节校验
- `fx30_og_tables.h`：**4K OG CP 侧核心补丁表**（10 项）：
  两个 3000 字节 picture record + geometry/crop/stream0/stream1/LC/readout/寄存器矩阵
  + 输出尺寸 3840×2160→3840×2560（0x155d444）
- rc=0 全部校验通过。这是 FX30 4K OG 的传感器+输出侧完整 CP 数据载荷

### 完整模式还缺（按依赖序）

1. stored drive-parameter records 运行时层（指针链定位 + per-mode 0x160 字节记录，
   kit 有 NTSC/PAL 双变体数据在 design JSON stored_records 里，未生成）
2. AP 侧编码器补丁（ogfile2560_hs_s_fx30_v2，107 点，av-cam 内存，memory_patch 路径）
3. lcd32dsq 屏幕布局（CP RAM 站点）
4. Pilot 模块本体：verify-before-write + 模式状态机 + 菜单
5. 1080 超采 / 5.76K：同样流程，数据在 cp_1080p_os_tables.h(a6700)语义 + og57n/og57cp 设计

---

## 2026-12-12 QEMU 补丁机器验证突破（本阶段最重要里程碑）

**OG 补丁机器在 QEMU 全链路验证通过**：

1. `pilot/tools/scan-og-sites.py`：在 live QEMU 内存中定位全部 9 个 OG 补丁站点（9/9），
   每站点 4 份拷贝。**关键架构发现：CP 表不在 24GB 主 RAM 对象里，而在一个独立的
   ~1.4GB QEMU 内存 region**（host VA 紧邻主 RAM 之前）——QEMU 把 CP 内存建模为
   独立 memory object。这解释了 sen_dma 失败之外的第二个事实：guest 侧 /dev/mem
   扫描需先确认该 region 的 guest 物理映射（fx30_qemu.py 未明示，待查）。
2. `pilot/tools/og-engine.py`：**参考补丁引擎**——定位→verify stock→写入→读回校验→
   失败全量回滚。host 侧对 live QEMU 实测：9/9 站点 write+verify+restore 全部通过。
   引擎逻辑与真机 cp_mem 版完全同构，只差内存访问通道——**这就是将来 C 模块的参考实现**。
3. 状态缓存：engine-state.json 按 pid 记录命中地址，二次操作免扫描。
   拷贝不移动，补丁后 VA 不变——扫描只需 stock 探针（9 个），单遍多探针。

**测试序列纪律更新（用户指示 2026-12-12）**：不再用完整 bootseq 按键序列跑测试，
改用快速 RAMFX 启动路径。内存内容类实验与开机按键序列无关。

### 下一步（按优先级）
1. ~~og-engine 全周期实测~~ **已完成 2026-12-12**：apply→PATCHED→restore→STOCK，
2. 菜单集成：RAMFX 菜单加 Video Mode 页（Stock/4K OG/5.76K OG/1080 OS），
   状态机 + imlog 报告；QEMU 内写入通道=host harness 触发或暂不写（先验菜单）
3. stored records 运行时层 + AP 编码器补丁（真机才需要，QEMU 无法验效果）
4. C 版 cp_mem 移植（真机）
5. CL 引擎：gamma/矩阵复合（大工程，排 OG 之后）

## 2026-12-12 VMODE 菜单首测结果 + 新需求

- CAT 页 4 行显示正常，lazy-visibility 假设在新边界成立
- **新需求（用户）**：需要能进入动态拍摄模式（movie mode）才能实测 VMODE。
  实施路径候选：
  a. 键注入白名单加模式转盘/视频键（参考 fx30-input.c key_mask，需先查原厂键码）
  b. VMODE 行可用性谓词改为 movie-mode-only（AV 体系已有 still_mode() 检查范式，
     需要找到 movie 状态 getter——appFw 里应有对称接口）
  c. QEMU 侧确认模式切换后 CP 模式表内容是否随模式变化（扫描对照实验）

## 2026-12-12 用户规格澄清：OG 功能族定义与模式指示设计

### 功能族（用户定稿）
OG 功能分为三个，规格递减：
| 模式 | 分辨率 | 帧率 | 编码格式 |
|---|---|---|---|
| **4K OG**（基础 OG） | 3840×2560 3:2 | 24p/25p/50p(PAL) | **XAVC HS/S/S-I 全支持** |
| **5.76K OG** | 5760×3840 3:2 | 24p/25p 限定 | 限定规格 |
| **1080p OS** | 5952×3348 全读出超采→1080p | HD 24-60p | 限定规格 |

（a6700 video_modes 实证注释头完全一致；FX30 v2 kit 验证过 HS 4:2:2 10-bit
起录重启——FX30 上 HS 支持性需单独验证，不能照搬 a6700）

### 模式指示设计（用户要求，wildcard 机制）
- **用原厂 Movie File Format 菜单/FN 菜单的文件格式文本来指示当前激活的模式**——
  wildcard 做法是 dynamic native label override（video_mode_menu.h:1845 起，
  "Dynamic Native UI File Format Label Overrides"）：改写原厂文件格式项的显示文本，
  例如 XAVC S 4K 的位置直接显示成 "4K OG" 或带帧率信息
- 菜单项命名本身携带帧率：a6700 范式 "4K OpenGate (24/25/50p)" / "5.76K OpenGate (24p/25p)"
- 选择时 toast 反馈（show_toast "Video Mode: ..."）
- **互斥状态机**：三模式 100% 互斥（video_modes.c:2030，CP idx3/idx10 和 3:2 VDF 不撞车）
- 帧率限定语义：选了某模式后，不支持的帧率/格式组合应该如何表现
  （拒绝/回落/隐藏——需读 video_mode_menu.h 的 override 逻辑细节，下轮做）

### 下一步实施顺序更新
1. 精读 video_mode_menu.h label override 机制 + pilot_menu_ui 接口
2. FX30 的 Movie File Format RID 定位（对应 a6700 string_*_func_j.uxc 的 FX30 6.01 版本）
3. 菜单行标签改成带帧率格式："Mode: 4K OG (24/25/50p)" 等
4. 互斥状态机移植（三模式+Stock 四态）

## FX30 sensor map 实证规格（PORT_NOTES.md，覆盖 a6700 假设——用户指示）

**帧率（FX30 真实 sensor map，五个补丁驱动模式）**：
- `0x8c0`: 23.976p(60Hz)/24.000p(50Hz)；`0x820`/`0x880`: 29.97p/25p；`0x890`/`0x8d0`: 同速率 line length 360（高基准 ISO）
- read-out 2014 行周期，适配 24p(4410) 和 30p(3528) 有余量
- **4K OG = 23.98/24/25/29.97p，无 50p/60p**（a6700 的 50p PAL 不适用 FX30）

**格式（FX30 真机实证）**：
- XAVC S 4K 23.98p/25p：已验证录出完整 3840x2560
- XAVC HS 4:2:2 10-bit：起录即重启，FX30 上不可用（至少 4:2:2）
- XAVC S-I：未验证
- 5.76K OG：从未上机，帧率规格未定（read-out 推算上限 24/25p）
- 1080p OS：FX30 的 5952x3348 全读出窗口是现成原料，规格待推导

菜单标签已修正为 "4K OG 24/25/30p"。5.76K/1080OS 标签帧率在真机验证前只是占位。

## 2026-12-12 上游重大发现 + 用户三项指示

### 上游 fx30-open-gate-test 已有实测（此前未审阅！）
- **1080p OS 已真机实测**（contrib/fx30-6.01-1080p-oversample，Gustavo 六段样片）：
  仅 4 条 Thumb-2 指令补丁，让 1080p 59.94p(NTSC)/50p(PAL) 路径改用驱动模式 0x0820
  （6K 1:1 读出）替代 0x0B20（3x3 跳采）。实测：中心锐度+32%、细节 ROI +59%、
  时域 MAD 降 30-38%，FOV 与 4K60 一致。**架构启示：这是 CP 指令补丁路线，
  不是传感器表路线——与 OG 完全不同的 patching 层面，且只用 2 个 CP RAM 页**
  帧率覆盖：仅 HD 50/59.94p 路径（不是 a6700 的 24-60p 全段）
- HDMI 3:2 OG 监看设计（contrib/fx30_hdmi_3x2）、NRT XML 3840x2560 元数据（contrib/fx30_nrt_xml）、
  OG 坏点/热点修正（ddxbase_fx30_v1，offline-emulated）均已存在
- **wildcard v1.4**：Wild Shooting/Looks/Setup、Leica looks（CL 移植参考更新）

### 用户指示 1：XAVC HS 选项（"6700 能用 fx30 应该也能"）
- 现状证据：HS 4:2:2 10-bit 起录即重启（PORT_NOTES）——但视为**可修的 bug 而非物理限制**
- 新增工作项：HS 重启根因调查（编码器描述符/dual-core 配置在 HS 路径的差异），
  目标=4K OG 支持 XAVC HS。菜单/文档标注为实验选项

### 用户指示 2：sen_dma/wildcard 方法 QEMU 重试
- 理由：QEMU 内存布局已修（slab 案后）+ 已确认 CP 表在独立内存对象中真实存在
- 重试设计：cpprobe 加 wildcard 语义对照（param 顺序/方向标志逐位验证）、
  只扫已知含表区域（不再全空间盲扫）、区分 retcode/buffer-quiet/hang 三态
- 若仍死：pilot cp_mem patch-handler 路线在 QEMU 的可行性评估（0x7E 命令注入）

### 工作项重排（OG 主线）
1. 1080p OS：直接移植上游 L41/L42 方案到 RAM-only 加载链（最简单、已真机验证！）
2. 4K OG：og-engine 已验证 + HS 修复调查
3. 5.76K OG：排最后（从未上机）

## 帧率限制设计（用户确认 2026-12-12）

**机制事实**：OG 补丁是按驱动模式打的（0x820/0x880=29.97/25p、0x8c0=24p 等），
每个驱动模式本身就是特定帧率——所以选 50/60p 时相机走未补丁的驱动模式，
OG **天然不生效也不崩溃**（静默回落 stock 画质）。

**用户确认的 UX 要求**：帧率要做显式限制，不能静默。可选行为（定稿前需读
video_mode_menu.h 看 a6700 怎么做）：
a. OG 激活时隐藏/置灰不支持的帧率档（50/60p、120p）
b. 选不支持帧率时 toast 提示并回落
c. 文件格式栏标签带帧率适用范围（wildcard 已有此传统：名字里写 24/25/30p）

帧率支持矩阵（FX30 sensor map 实证）：
- 4K OG: 23.98/24/25/29.97p ✓；50/60p ✗（读出 2014 行周期放不下）；
  120p ✗（那是 HD 跳采路径，完全不同的模式）
- 1080p OS（上游 L41/L42）：只覆盖 HD 50/59.94p 路径；HD 24-60p 其余档未改
- 5.76K OG：未定（未上机）

## 2026-12-12 CL 侦察突破：wildcard v1.4 架构解密（a6700_looks_pack_ram.c）

**颠覆性认知：CL 不需要 cp_mem/patch-handler**——wildcard 是纯 CP **数据表** 写入，
ZERO-mprotect ZERO-CP-CODE-PATCH。整条链：

1. **写入通道 = sen_dma 弹跳 DMA**（就是我们的 cpprobe 试的那条！）：
   `sen_dma(dir, src, dst, size)`，dir 0=AP→CP 写，dir 1=CP→AP 读；
   dmm_alloc 分配弹跳页 + /dev/mem mmap 得到 CPU 可写 staging 缓冲，
   2048 字节分块搬运。**QEMU 失败源于 DMA 引擎未被模拟，与 CP 是否执行无关——
   真机上 wildcard 就在用这条链，FX30 大概率通**
2. **切换协议（安全顺序，每次转换都走）**：
   a. 先把直挂描述符 desc[37..44,1,11,4,14] 和 mode[0,1,13]、稀疏 pmap 还原 stock
   b. 清零 6 个辅助描述符 desc[2,12,9,19,3,13]——CP 永远看不到 NULL/半写表
   c. 写载荷洞穴 + 干净辅助描述符 + slots 22..28（scrub 29）
   d. **最后**翻 mode 表重定向 + 直挂描述符 + pmap，读回校验
   e. 绝不用 Picture Profile slots 20..36
3. **接口与 ramfx 菜单 stub 完全同构**：`a6700_apply_look_pack(int)` /
   `a6700_get_look_pack(void)` —— 我们的 `ramfx_apply_look_pack` 就是照这个预想的
4. WBI 暖睡自愈：检测暖睡后 CP 部分复位并自动修复——真机必须有的健壮性
5. 包内容：gamma+chroma+matrix 三组表 per 模拟；FL2/FL3 来自 FX2 固件家族
   （**FX30 固件里可能就有休眠的 FL2/FL3 表——巨大捷径假设，待验证**）

### CL 移植工作分解（按依赖序）
1. FX30 CP 内存地图：desc 阵列/pmap/mode表/slots 的 FX30 地址（对照 a6700 解剖，
   用已晋升的 desc-*.py 工具链 + cpapp-b.bin 明文区）
2. sen_dma 真机验证（一次性 USB 实验，wildcard 已示范用法；QEMU 重试仅作对照）
3. 载荷移植：fuji/fl23 spec 的表数据是否 FX30 兼容（BIONZ XR 同代，
   大概率直接可用或微调）；FL2/FL3 休眠表假设验证
4. 切换引擎 C 实现（照 wildcard 协议，接 ramfx_apply_look_pack）
5. 菜单接线 + 文件格式栏/创意风格栏标签指示


## CL 内存地图扫描——第一轮结果（2026-12-11）

**阴性结果（重要）**：按 a6700 形状（6x同 u32 + tail）盲扫 cpapp-b.bin 明文区，
唯一像样的命中 0xba4750（main=0xdf4e2c）已证伪——0xdf_xxxx 区域是 **ASCII 字符串/日志指针表**
（Interruption in command received、INPUT_CP_010M 等），重复模式来自日志指针表的
默认字符串重复，非数据表描述符。a6700 形状的静态盲扫在 FX30 文件镜像上不可行。

**根本原因推断**：a6700 的描述符数组位于运行时 RAM（CP VA 0x010d8xxx，~16.9MB），
不一定存在于静态加载镜像中——可能是运行时构建的。wildcard 的全部工作都在 live RAM 上。

**修正后的路线（锚定反查法）**：
1. gamma-bridge3 已验证：先在 live RAM 定位 gamma 地标的真实 VA（QEMU 内存扫描，og-engine 基建现成）
2. 用地标 VA 作为搜索钥匙：扫描全内存找 6x该 VA + tail 的 28 字节结构——
   目标化搜索，假阳性率趋零（字符串指针不会恰好指向 gamma 表）
3. 找到描述符数组后，数组内部结构给出全部槽位地图，进而反推 pmap/mode 表

**前提**：需要 QEMU 运行中（或现有内存 dump）。扫描工具：ramfx/tools/desc-scan.py +
og-engine 的 /proc/pid/mem 读取链。


## CL 描述符扫描——决定性结论（2026-12-11 晚）

**双重阴性证据，结论确定：FX30 不存在静态描述符数组**
1. live RAM 锚定扫描（cl-anchor-scan.py）：全镜像跨度 0x108000..0x106c4a8，
   774,928 个 6x-repeat 候选，gamma 簇锚定命中 **0**
2. 离线静态文件密度扫描：无过滤条件下全部「高密度簇」均为重叠窗口伪影
   （同一 u32 长重复串的滑动窗口），无一处存在 stride-28 多主指针数组

**物理定论**：a6700 描述符数组在 CP VA 0x010d8xxx（17.7MB）——
**超出 FX30 cpapp-b.bin 文件全长（0x106c4a8 = 17.1MB）**。
描述符是 CP 启动时 runtime 构建的，位于静态镜像之后的 RAM 区。
**QEMU 不执行 CP → 描述符在 QEMU 中物理上不可能存在。CL 描述符侦察是 QEMU 验证硬边界。**

**可行替代路径（按成本排序）**：
A. **静态反汇编**：CP 固件代码里必有描述符构建逻辑——反汇编 cpapp-b.bin
   代码区（反推 0x010d8xxx 区的写入指令），离线还原槽位布局。无需真机。
   Ghidra/rizin ARM 反汇编，工作量大但路径确定。
B. **真机内存扫描**：USB RAM-only 链读取 CP 内存（kit 已有内存访问能力），
   gamma 锚定扫描在真机 live RAM 上一次出结果。需要真机操作窗口。
C. wildcard a6700 的布局直接移植假设——最廉价但风险最高，仅作 fallback。

**CL 路线图因此重排**：先做 A（静态反汇编，纯 offline），B 作为验证手段。
QEMU 在 CL 线上的角色收缩为：菜单 UX 验证 + AP 侧引擎逻辑验证（gamma 复合数学、
状态机、回滚）——凡是「CP 内部结构」相关的一律真机/静态分析。


## sen_dma FX30 移植——突破性侦察结果（2026-12-11 深夜）

**FX30 libsencore.so (381424B) 未 strip，三函数全是导出符号，可直接 dlsym**：
- 0xecd0  dmm_alloc(u32 size, u32 *handle)   (_Z9dmm_allocjPj@@Base)
- 0xeed4  dmm_free(u32 handle)               (_Z8dmm_freej@@Base)
- 0x13c24 sen_dma_transfer                   (sen_dma_transfer@@Base)

与 a6700 的对应偏移差一致（alloc/free 均 -0xd0），序言字节签名跨机型同源命中。
**意义**：wildcard 的 sen_dma 通道在 FX30 无需逆向签名扫描——符号直接可解析，
移植成本骤降。a6700 参考值：lib 385520B，alloc 0xeda0/free 0xefa4/dma 0x13d90。

**wildcard sen_dma 调用语义**（a6700_looks_pack_ram.c 解剖）：
  sen_dma(dir, cp_va_aligned64, buf_phys, len) — dir 0=CP->buf 读，1=buf->CP 写
  单笔上限 4096（CP_PAGE），64 字节对齐；bounce buffer 由 dmm_alloc 分配（物理连续），
  /dev/mem mmap 拿物理地址；写操作=读-改-写整 span。

**待验（QEMU 实验设计）**：guest 内 dlsym 解析三符号 → dmm_alloc 分配 →
sen_dma_transfer 读一块已知 CP 表区 → 核对内容。三态判定：返回码错/静默无数据/挂死。
QEMU 无 DMA 硬件模拟，预期失败——但失败方式决定真机路径设计。
boot 参数：--power-save-off 已纳入标准启动。


## DMA 模拟三路线评估（2026-12-11 深夜，回答「QEMU 如何开 DMA 模拟」）

**上游重大发现：fx30-qemu/tools/fx30_cp_cpu.py (329 行) —— 契约式 Unicorn CP 仿真器已存在**：
- 可执行 5 个 CP 函数：LOOKUP/PATCHER/SELECTOR/MOVIE_MAPPER/CAPABILITY
- 内存地图已部分解码：MODE_TABLE=0xD10D68, MODE_COLUMNS=0x1039938,
  PATCH_TABLE=0x1038D1C, VTABLE=0xD10C4C, 描述符区 0x1123DE8..0x112420C（265 个，u32 stride-4，
  由静态指针数组 0x1038904[261]+0x10388F0[4] 索引）, CONTROLLER_SLOT=0x13BD0D8
- PATCHER 仿真会真实执行描述符写入（desc+2 单字节=模式索引字节）——这是传感器模式描述符，
  与 a6700 的 28 字节 gamma 管线描述符是**两套不同结构**
- test_fx30_cp_opengate.py 已用仿真验证 OG 逻辑——对 OG 线直接有用

**三路线对比**：
A. QEMU 硬件 DMA 设备模型：逆向内核驱动 MMIO 接口+写 QEMU device——数周成本，
   且即使完美，CP 不执行→runtime 结构仍缺席→对 CL 核心侦察无帮助。**不推荐**
B. 用户态 memcpy shim：LD_PRELOAD/patch libsencore 把 sen_dma_transfer 换成 memcpy。
   CP 镜像在 QEMU 主 DRAM 中真实存在（扫描实证），读写能端到端跑——
   可验证 wildcard 全部软件逻辑（对齐/读改写/校验/状态机）。**推荐先跑，成本低**
C. 扩展 fx30_cp_cpu.py 仿真 CP boot 至构建 runtime 结构：理论可离线算出真机布局，
   连相机扫描都可能省掉——但 boot 碰硬件外设会卡，需建模外设，深坑。**方向正确，渐进投入**

**结论：B 验证软件逻辑 + C 渐进扩展 + 真机扫描兜底 = CL 完整验证策略。
A（硬件 DMA 模拟）投入产出比最差，放弃。**


## B 方案 memcpy shim 实施规格 + 首轮实测（2026-12-11 深夜）

**实测数据（运行中实例 pid 58）**：
- RAM 区：host VA 0x7ccb17e00000，size 0x600000000（24GB 单区）
- cpapp 镜像基址：host VA 0x7ccb29e6f948 = RAM 区偏移 0x1206f948（~288MB 处）
- 若 1:1 映射 GPA 0x40000000 起 → 镜像 GPA ~0x5206f948（每次 boot 会变！）

**关键架构认知（shim 设计前提）**：
1. cpapp 镜像在 QEMU 主 DRAM 里的副本其实是 initrd/tmpfs 内容（/cp/cpapp-b.bin 文件），
   不是硬件放置的 CP 内存——**位置每次 boot 浮动，shim 必须动态扫描定位，不能硬编码 GPA**
2. og-engine 验证时发现的 OG 站点副本在「独立 CP 内存对象」（非 24GB 主 RAM）——
   疑似 sony-native patch 在机器初始化时创建的 CP 内存区。**B 开工第一步：
   枚举 QEMU 进程全部内存映射（/proc/pid/maps 全量），找出 CP 内存对象区，
   确认 kit 物理地址（0xc79440 等）在那些对象里的布局**——这决定 shim memcpy 的目标地址体系
3. guest 内 /dev/mem 能否访问取决于内核配置与内存拓扑——需先用 SHX 查 cat /proc/iomem

**shim 设计草案**：
- 静态 aarch64 二进制 cp-test，编译进 initrd（重建+快速重启，~3 分钟成本）
- 流程：mmap /dev/mem → 按 CP 内存对象布局 memcpy 读写 → wildcard 式对齐/读改写/回读校验
- 对照组：host 侧 og-engine 式 /proc/pid/mem 独立验证同一地址——双向印证
- sen_dma 语义包装：sen_dma_shim(dir, cp_va, buf, len) 内部=memcpy+对齐处理，
  接口形状与 wildcard 完全一致——**CL 引擎代码可以不加修改地在 shim 上跑，
  真机上只换实现不换逻辑**（这正是 B 的核心价值）


## B 路线侦查——内存拓扑实测记录（2026-12-12 凌晨，pid 58 实例）

**QEMU 进程内存映射实测**：
- 24576MB @0x7ccb17e00000 = guest RAM 本体（-m 24576 单区）
- **1422MB @0x7ccab6b48000 = 谜之对象**：内含 cpapp 副本（偏移 0x82453c，非页对齐），
  开头有 ASCII hex 串（0707010000FDBA00 文本形式）——og-engine 的 OG 站点副本就在这里
- 1023MB @0x7cd120000000 = **TCG 翻译代码缓存**（开头是 x86_64 指令，tb-size=1024 实证）
- 64MB x2 等更小对象若干

**DTB 实测**：memory@40000000 节点 reg=<0x04 0x00 0x02 0x00>——
若 address/size-cells=2：base=0x400000000(16GB) size=0x200000000(8GB)。
**guest DRAM 在高地址（仿相机内存拓扑），低位 0x108000+ 的 CP 物理地址不在 guest RAM 里**

**三大未解问题（下轮第一步，按序）**：
1. **console.log 开机段就有内核内存布局信息**——离线在磁盘上，直接 grep
   Memory/zone/cma/memblock 行即可回答大半问题，零成本但还没做
2. 1422MB 对象的真实身份：guest RAM 碎片？sony patch 隐藏设备？initrd 加载副本？
   区分实验：对同一 OG 站点，主 RAM tmpfs 副本 vs 1422MB 副本，写一边看另一边变不变
3. guest SHX 通道本轮死亡（canary 无回显、navq 被消费但无执行、fx30-key.request 卡 HELD）——
   guest shell 疑似 wedged 或串口彻底腐蚀。重启 QEMU 后需重新验证通道健康度再投入实验

**Shim 设计决策点**（取决于问题 1/2 的答案）：
- 若 CP 低地址物理区在 guest 不可见 → shim 必须用「动态扫描+符号定位」在 guest RAM 里找
  cpapp 副本操作（QEMU 特化路径），或用 host 侧桥接
- 若 sony patch 有隐藏 CP 内存映射 → 直接用其 GPA，最干净
