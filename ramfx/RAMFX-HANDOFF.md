# RAMFX 交接提示词（2026-12-11 末定稿）

本文是 ramfx 工作线的唯一权威交接入口。新会话开场把「开场提示词」整段贴给 AI 即可；
细节不复制进本文，只给索引——读索引指向的文件，不要凭记忆重建。

---

## 开场提示词（整段可复制）

```
你在 E:\ProgramProject\Builder\fx30-fw-search 仓库继续 FX30 6.01 的 ramfx 工作线。
先读 ramfx/RAMFX-HANDOFF.md 全文，再读它索引到的当前任务文件，然后告诉我你理解
的当前状态和下一步。红线：GLIBC≤2.17、单 QEMU 实例、启动前完整重启 WSL、
真机纪律按 reference/fx30-open-gate-test/AGENTS.md。默认启动=纯原厂零启动序列，
不许恢复任何 bootseq 自动按键，不许往 /root 或 / 丢散文件。
```

---

## 1. 定位

ramfx = FX30 6.01 的 QEMU 运行时菜单实验（RAM-only、LD_PRELOAD 载荷、
借鉴 wildcard 原生菜单思路）。不是真机部署方案。OG/超采移植归 **pilot 线**
（外部参考文档 `pilot/FX30-OG-HANDOFF.md`），CL 滤镜引擎归本线。

**分离纪律**：ramfx 会话不修改、不构建、不验证 `pilot/` 实现；pilot 只作为
外部参考。除非用户明确要求切到 pilot 线，所有工作成果写入 `ramfx/` 或共享
`qemu/`/`tools/`，不得写入 `pilot/`。反过来，pilot 会话也不把 ramfx 当作
实现依赖；两边只允许引用对方已冻结的证据。

## 2. 状态快照（2026-12-11 末）

### 已验证（QEMU）

- RAMFX 原生菜单两级 pseudo-三级结构：入口/子页/返回/重进/`*` 当前值标记全通过
  （v2 run ramfx-native-20261211-093347-5a1M；v3 去掉 Back 行后未回归）
- RAW getter/setter 读回链 `5→1→0→5`；Burst 部分档位读回链
- IMLOG 串口提取链、按键两边沿回执
- 按键防丢包重试逻辑已修（bytes/str 类型 bug，9500fd5），实战中观察 imlog

### 本日整改（18281c8 起，全部已提交）

- **默认启动 = 纯原厂**：`bash ramfx/start.sh` 裸调用即 stock-control；
  mod 需显式旗标（`--native-menu`/`--runtime`/`--entry-preview`/`--layout-probe`/`--cp-probe`）
- **零启动序列**：bootseq 默认 0；navdriver 的 `/root/bootseq.txt` 隐藏回退已废——
  那是「每次开机自动进菜单设置页」事故的真凶
- EXPOSURE_MODE（0x71c7）在 fx30-input key_mask 中无条件放行
  （原为 FX30_PIXEL_SHIFT_OBSERVE 门控）——**已构建未实测**
- `/root` 与 `/` 散文件全部归档（`/root/archive/`）；navdriver 运行时输出改道 `/tmp`

### 重大发现：相机每次开机落在出厂首次向导（语言选择页）

- 原因：Backup 不持久——`/setting/Backup.bin`（2.25MB）运行时真被写入，
  但 rootfs 在 RAM，关机即蒸发；`backup.ko` 以 `Backup_save=0` 加载
- **后果**：开机必须手动完成向导（语言→日期时间）才能进拍摄界面；
  向导态下 EXPOSURE_MODE/MENU 等键语义全都不对——之前大量「按键无效」
  现象需重新归因
- **已设计的低成本修复**（未实施）：完成一次向导 → dd|gzip|串口提取链捞回
  Backup.bin → 重打包进 initrd → 以后开机直进拍摄界面。
  风险点：Backup_save=0 是否拦截运行时保存，需先对照实验

### 未验证/未通过

- Mid 档位曾遇 QEMU 基线 `mm/slab.c:2984`（原厂对照也会崩，不算 ramfx 失败）
- EXPOSURE_MODE 修复后从未在「拍摄界面」状态实测过——下次开机首要验证项
- QEMU 无 CMOS：ARW 编码/位深/连拍帧率/缓冲/写卡永远验不了

## 3. 操作规程

### 启动（默认即正确）

```bash
# WSL 完整重启后，以 root：
bash ramfx/start.sh                    # 纯原厂（默认）——日常验证用这个
bash ramfx/start.sh --native-menu      # RAMFX 菜单实验
bash ramfx/start.sh --prepare-only     # 只打包不启动
```

- 启动后无按键自动序列。相机在向导页——keypad 手动完成（`sudo python3 /root/qemu/kit/keypad.py`）
- 已有 QEMU 运行时脚本拒绝启动；杀实例用 `pkill -f 'navdriv[e]r'` + 按 pid kill qemu
  （**命令行里禁止出现裸 qemu-system-aarch64 字样**——pkill 会自杀，AGENTS.md 教训 9）
- `bash -c` 嵌套里 `$变量` 会被 PowerShell 吞掉——复杂脚本一律 base64 通道
  （PowerShell 侧 `[Convert]::ToBase64String` → WSL 侧 `base64 -d | bash`）

### 验证取证

- 帧：`menu-runs/<run>/frame-*.ppm` → `python3 ../../ppm2png.py .`
- SHX 投递：文件写入 `/tmp/navq/<纳秒时间戳>`，内容 `SHX:` + hex(命令)；
  输出在 `/tmp/sh-out.txt`（**已不在 /root**）
- guest busybox 无 wc/tail/head；探针只用 cat/grep/ls/echo；`$变量` 和反引号会被 SHX 吃掉

### menu-observe.so 修改链（fx30-input 等按键桥）

```
编辑 qemu/kit/overlay/guest/ui/*.c（canonical，同步 clone 副本）
→ cd /root/fx30/fx30-qemu && bash tools/build-ui.sh
→ cp runtime/analysis/ui/menu-observe.so runtime/analysis/menu-root/simulation/
→ 下次 start.sh 打包自动带上
```

## 4. 硬边界（已实证，不要再试）

- **QEMU 不执行 CP**：sen_dma 在 QEMU 不通（cp-probe 9 轮结案）；
  CP 运行时结构（描述符/pmap）在 QEMU 物理上不存在——CL/OG 效果只能真机验收
- **FX30 无静态描述符数组**：a6700 式 28 字节描述符是 CP 运行时构建在
  cpapp-b.bin 末尾之后的 RAM（17.7MB > 文件全长 17.1MB）。锚定扫描+密度扫描双结案
- QEMU 可验：菜单 UI、AP 侧逻辑、getter/setter 读回、内存扫描
- GLIBC ≤2.17 是真机载荷红线（.symver 绑老版本）
- WSL 变量展开陷阱、pkill 自杀、/mnt 拷贝静默失败——见仓库 AGENTS.md 血泪教训全表

## 5. 工作主线

### CL 滤镜线（本线主攻）

当前在 **C1/C3 之间**。已完成的关键侦察：

- FX30 libsencore.so **未 strip**：`dmm_alloc`@0xecd0 / `dmm_free`@0xeed4 /
  `sen_dma_transfer`@0x13c24 可直接 dlsym，与 a6700 签名一致（41cac83）
- wildcard CL 是纯数据表写入（无 CP 代码补丁）——sen_dma 就是生产通道
- DMA 模拟评估结论（f8e8746）：走 **memcpy shim（Path B）**——接口形状与
  wildcard 完全一致，CL 引擎不换逻辑只换实现；`ramfx/cp-test.c` 已编译注入过
  但实验未跑完，是下次开机的待办
- 描述符获取只剩两条路：**A. 静态反汇编 cpapp-b.bin 代码区**（offline 主线）/
  **B. 真机 gamma 锚定扫描**（一次性投资，同机两冷启+跨机验证协议）

待办顺序：cp-test 跑通（QEMU 内 shim 验证）→ EXPMODE 实测 → Backup 持久化 →
静态反汇编挖描述符构建代码。

### 菜单线

v3（无 Back 行）已构建未回归；文件格式字段动态覆写（wildcard 式）未做——
需要 Movie File Format 菜单 RID 定位；pilot_menu_ui 只作外部机制参考，不作为 ramfx 依赖。
细节：`menu-investigation.md`（移植稳定事实）、`menu-next-plan.md`（v2/v3 实施记录）、
`test-plan.md`（验收标准）。

### a6700 风格快门音效（待办）

排在 CL 首轮滤镜包验证之后。先在 FX30 QEMU 中确认快门事件、现有音频服务和可观察的播放状态，再确定音效接入点。音效使用自制或已获授权的素材，以 a6700 的快门听感为参考。

QEMU 验收检查按快门是否触发一次播放、连拍时播放是否积压，以及静音时是否保持安静。启动日志中的 `FULL_SOUND_OWNER_READY` 只证明音频服务就绪；播放输出和实际听感分别记录，真机听感另行验收。

### OG / OS 录制规格（待办）

| 项目 | 当前证据 | 下一步与通过条件 |
|---|---|---|
| HD OS 50p / 59.94p 码率选择 | FX30 6.01 参考补丁只切换传感器读出，1920×1080 的编码参数沿用原厂 XAVC S HD。RAMFX 目前列出两档参考模式。 | 核对 PAL / NTSC 各自的原厂录制质量档位和读回。逐档拍摄，通过文件尺寸、平均码率、帧率和解码验证。 |
| 2K OS 2048×1080 | RAMFX 有信息条目，输出待验证。 | 核对传感器读出、缩放、编码和封装尺寸，取得可独立解码的样片。 |
| 5.7K OG 5760×3840（3:2） | 参考项目完成离线仿真，100M 及以上设置约 300 Mbps。尚无 FX30 真机验收。 | 先复核独立的 5.7K 缓冲、缩放、编码和封装链，再验真实帧尺寸、帧率、码率、连续录制和恢复。 |
| HD / 2K 级 OG | 现有参考项目尚无 FX30 实拍记录。 | 先确认可用的 3:2 读出与输出组合，并测量画幅。1920×1080 和 2048×1080 的 OS 验证结果单独记录。 |

RAMFX 负责菜单入口与参数读回。传感器、编码器引擎与真机录制验证按独立 Pilot 线的记录推进。

## 6. 文档/工具地图

[版本交接与快速验收](../docs/version-validation.md)

| 文件 | 内容 |
|---|---|
| `ramfx/evidence/dev-plan-cl-og.md` | CL+OG 联合侦察时期历史档案（已冻结；CL 证据仍必读，OG 所有权归 pilot） |
| `ramfx/menu-investigation.md` | FX30 vs a6700 菜单结构差异、gid 数组、键路由 |
| `ramfx/test-plan.md` | 验收基线与放行标准 |
| `ramfx/evidence/r3-static-setters.md` | 原厂 setter 静态分析 |
| `ramfx/tools/` | cl-anchor-scan.py、gamma-bridge3.py、scan-cp-matrices 等宿主工具 |
| `pilot/FX30-OG-HANDOFF.md` | 外部 pilot 线交接（OG/超采/帧率限制规格；只读参考） |
| 仓库 `AGENTS.md` | 12+ 条血泪教训，任何会话开始前必读 |

## 7. 真机红线（摘要）

USB RAM-only、拔电池复原、先只读 dump 再写入、旧值校验、
同型同固件（6.01）布局一致已由 OG kit 跨机实证。
Loader 类（持久化开机自启）一律按 `reference/fx30-open-gate-test/AGENTS.md`——
那是另一套更严的标准，普通 kit 不适用但绝不能混淆。
