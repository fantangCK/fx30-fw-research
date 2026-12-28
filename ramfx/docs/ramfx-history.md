# RAMFX 历史设计与测试记录

以下内容为历史记录，正式构建以 `../build-camera.sh` 和 `../build-package.sh` 为准。

> 注：文中 `evidence/`、`Looks-Test4.md`、`menu-investigation.md`、`RAMFX-HANDOFF.md` 等链接指向未入库的本地工作文件，仅作历史线索保留。


## Looks-Test4.md

# FX30 6.01 Looks Test 4

Test 3 真机反馈为 Look Applied，切换 ST、VV 后用户仍未看到画面或名称变化。该提示只确认矩阵事务成功。Test 4 保留该事务，新增只读 Check Looks。发布版默认关闭。

## 机内操作

1. 在 RAMFX 的 Looks 选 Fujifilm，退出到原厂 Creative Look 列表，浏览 ST、VV，再退出。
2. 打开 RAMFX → System → Diagnostics，按一次 Check Looks，拍下前三行。无需 Start Trace。
3. 记录完成后，回到 Looks 选 Original。

第一行 Names 和 Help 是本次加载后，选择扩展滤镜期间，经过文本接口的原厂名称与帮助资源位图。低位到高位为 ST、PT、VV、VV2、FL、IN、SH。0 表示未命中该组资源，不能由此判断图像处理效果。

第三行 MDCUG 分别检查模式表、描述符、Chroma 索引、Chroma 槽、Gamma 候选区。+ 表示符合本机离线样本，X 表示内容不同，! 表示读取失败。右侧是第一个差异或读取失败的地址。全部通过仍不能证明候选空间独占、运行时选用该表或出片效果。

## 离线核对

参照 [Wildcard 切换顺序](../../reference/wildcard/src/a6700_looks_pack_ram.c#L641) 和 [参数表](../../reference/wildcard/src/a6700_fuji_spec.h)。FX30 原厂 CP 镜像里的 Gamma 描述符与静态、视频曲线分开校验。ST、VV 使用辅助描述符，SE 保留原厂 BW 曲线副本。BW 的 Acros 和 Mono HC 依赖 Gamma，Test 4 未启用这两项。FX30 采样的 Chroma 28、29 槽非空，离线模型保留两槽，使用 30 作为候选替代。矩阵索引不随 Chroma 改号。

以下命令使用本地原厂 CP 镜像和含 CP Chroma 页的采样目录。输出目录需为空。离线模型使用已知的原厂矩阵索引和空辅助槽，不能代替对相机实时状态的检查。

```bash
python3 ramfx/tools/looks601.py "$CP" "$CAPTURE"
RAMFX_LOOK_CHECK=1 RAMFX_STOCK_CP="$CP" RAMFX_CL_CAPTURE="$CAPTURE" \
  bash ramfx/build-package.sh --diagnostics "$CAMERA_ROOT" "$OUT"
```


## Looks-Test5.md

# FX30 6.01 Looks Test 5

Test 4 真机返回 `Names 7F Help 0` 和 `MDCUG +++++ 00000000`。七项名称资源经过文字接口，五组采样符合预期。尚未验证名称实际显示、候选区独占性、录制或出片。

Test 5 在诊断构建中启用 Gamma、Chroma、矩阵及 Still/Movie 映射。保留 FX30 原有的 Chroma 28、29 槽，使用 30 作为第七个扩展槽。FL2/FL3 对应 IN、SH。Fujifilm 和 Leica 增加 BW 的 Acros 和 Mono HC。NT、SE 保留原效果。原厂图标不会随文本资源自动变化。

停止录制，先通过 System → Diagnostics → Check Looks 读取原状态。Stock 为原厂表，Matrix 为旧版矩阵，Full 为完整表。仅当表内容匹配已知组合才允许切换。菜单加载不会自动写入色彩表。

1. 选择 Original。固定曝光与白平衡，在原厂 VV 下拍一张彩色场景的 JPEG 作对照。
2. 选择 Fujifilm，重新选择 VV，拍相同场景。查看 Check Looks 是否为 Full Fujifilm。
3. 切回 Original，再次检查应为 Stock。记录失败提示时保留原状态，不要连续重试。

切换先逆序撤销上一套配置，再写入目标。每次写入前检查完整对齐窗口，写后读回，最终复核整套表。未知组合拒绝写入。回滚失败后禁止继续切换。内存写入仍有相机异常风险，不能用读回结果代替 JPEG 或视频对照。

## Still 对照记录

机身读回 Full Fujifilm，Names FF、Help 0，用户确认名称已变。DSC04337 和 DSC04338 的相机记录均为 Vivid、1/100 s、f/4、ISO 3200、21 mm，间隔 19 秒。按约定顺序推测前者 Original、后者 Fujifilm，文件本身没有确认扩展包的标记。自动白平衡的红、蓝增益分别下降约 0.34%、0.20%。

将 ARW 可见区从 (26,20) 裁至 6192×4128，RGGB 各减黑电平 512，按 48×48 对应 JPEG 分块。保留首张四通道均值均大于 80 且第二张每通道相对变化小于 2% 的 3606 块。在首张 JPEG 蓝减红大于 60 的 610 块中，第二张减第一张 RGB 均值差的逐通道中位数为 (+5.60,+5.31,−9.61)。近中性块取 RGB 极差小于 18，暗部均值低于 80，亮部高于 150。暗部 736 块绿通道变化中位数 +2.99，亮部 944 块 −5.28。

支持 JPEG 已发生系统性色调和颜色变化。尚无固定白平衡的回切对照，不能单独归因到某张表，也不能据此外推预览、BW 或视频。

## 构建和离线验证

沿用 [Test 4](Looks-Test4.md) 的本机数据源。默认发布包不启用新引擎。

```bash
RAMFX_LOOK_TONE=1 RAMFX_STOCK_CP="$CP" RAMFX_CL_CAPTURE="$CAPTURE" \
  bash ramfx/build-package.sh --diagnostics "$CAMERA_ROOT" "$OUT"
tmp=$(mktemp -d)
python3 ramfx/tools/looks601.py "$CP" "$CAPTURE" --engine "$tmp/look-engine-data.h"
gcc -I"$tmp" -O2 -fsanitize=undefined,bounds -fno-sanitize-recover=all \
  ramfx/tools/test-look-engine.c -o "$tmp/test"
"$tmp/test"
```


## menu-investigation.md

# RAMFX 菜单移植笔记

本文只保留 FX30 6.01 原生菜单移植所需的稳定事实和当前边界。逐轮实验过程不作为文档保存；可复核证据保存在 `evidence/`。

## 1. FX30 与 a6700 的核心差异

a6700 Wildcard 使用红黑树注册非设置描述符；FX30 使用扁平 `gid` 描述符指针数组。不能把 a6700 的树节点、插入函数、高位虚拟 ID 或 GOT 发布方式直接搬到 FX30。

FX30 离线核验结果：

- 非设置描述符查找路径在 `appFw+0x1dbcec0`，通过 `0x47543b0` 加载数组 `0x48123d0`，按 `gid * 8` 取指针。
- `0x1dd13a8` 使用同一数组，并更新 `gid * 0x18` 的并行状态记录。
- 原厂状态初始化 `0x1dd15f0` 扫描 `0x25c0 / 8 = 0x4b8` 个表项；状态记录从 `0x78a7ee0` 开始，到 `0x78af020` 前结束。
- `0x1dd13a8` 查到描述符后无边界检查地写状态记录。高位 ID 会落到状态表外，因此 RAMFX 不扩容描述符表，也不使用未验证的高位 ID。
- `0x4706f30` 指向 `0x277` 控制器的 vtable 组，不是 `gid` 查找表指针。

复核命令：

```bash
python3 ramfx/inspect-menu.py /path/to/original/appFw.so
```

脚本只读并拒绝非原厂哈希。

## 2. 当前 RAMFX 菜单结构

当前实现使用：

- 父项：`0x4b7` 的非设置槽，不改同 ID 的原厂设置槽。
- 行 token：复用原厂 `0x277` 列表使用的 `0x1fc`；不重写其原厂查找槽。
- 展示：当前构建改用普通列表 `0x276`，列表区域为 `x=55 y=46 w=585 h=378`，每页 7 行；不再使用只留四行的 Wi-Fi 列表 `0x277`。
- 描述符：只复制展示字段和可见性条件，不复制原厂选项表、getter 或 setter。
- 发布顺序：先准备查找、工厂调用上下文和生命周期依赖，最后发布菜单行及计数。进程存活期间保留引用对象；不能安全撤销时不发布。

`0x276` 显示调整已交叉编译通过，依赖符号版本为 `GLIBC_2.17`；首屏行数/颜色、第二页和完整按键链仍需帧验收。

## 3. 按键和返回

FX30 按键经独立 GOT 槽分发：

| GOT | 目标 | 功能 |
|---|---|---|
| `0x4799dc0` | `0x259b274` | CONFIRM，激活/打开行目标屏 |
| `0x473e4a8` | `0x259b438` | BTN_RIGHT，打开 `0x2e0` |
| `0x4706080` | `0x2478260` | BTN_LEFT，列表内光标移动 |
| `0x477aaa0` | `0x259b328` | BTN_BACK |
| `0x47c1f28` | `0x259b3b0` | BTN_BACK2 |

实测 MENU 与 LEFT 在 RAMFX 子页内都会归一化到事件 `0xd878`。当前实现把 `0xd878` 定义为取消操作：不调用 setter，并使用 FX30 原件 `0x25d5c18` 的同形 manager/handle ABI 关闭子页。原厂组仍走原 handler。

不要根据共享 hook 的名称推断物理键身份；物理键到 `0xd878` 的归一化发生在更上层。

## 4. 原厂 setter

完整证据表见 [R3 原厂 setter 证据](evidence/r3-static-setters.md)。当前使用的主槽接口：

| 功能 | param | getter | setter | BKID / PDT |
|---|---:|---:|---:|---|
| RAW 主槽 | `0x387` | `0x1e312a0` | `0x1e48e90` | `0x2cf01d3` / `0x913a2` |
| Drive | `0x421` | `0x1e231fc` | `0x1e36a9c` | `0x2cf02ae` / `0x91690` |
| Continuous 速度 | `0x666` | `0x1e25684` | `0x1e36b28` | 见证据表 |

重要边界：

- RAW `0x387` 才是 oracle 写入集对应的 singleton；`0x38d` / `0x393` 是不同 BKID，不能误用。
- 三个 setter 都没有支持表前置检查和值域检查；RAMFX 必须自行白名单值并检查静态照片模式。
- `0x1100 → BKID 0x2cf013b → PDT 0x8ef80` 不在静态 setter/command 直接链内。它是否由后续通知或规则引擎联动，是 setter-only 连拍方案的动态证伪点。
- RAW 直选不更改 File Format，不在双槽上下文写入。
- Burst 只在 Single/Continuous 间切换 Drive；`Drive: Single` 不覆盖已保存的速度档。

## 5. 已验证行为

QEMU 按键、帧和 `FX30_RAMFX` 日志已验证：

- 入口、子页、返回和重进可用。
- RAW 读回链：`5 → 1 → 0 → 5`。
- Burst 读回链：Hi+ `0/0 → 1/0`、Hi `1/0 → 1/1`；另一轮验证过 `0/0 → 1/3 → 0/3`。
- `IMLOG` 提取链可读取 guest `/tmp/im.log` 中的 `FX30_RAMFX` 行。

代表证据：

- `evidence/i1-r1-r2-Cpi9-imlog.txt`
- `evidence/i1-r1-r2-QEgw-imlog.txt`
- `evidence/i1-lshJ-imlog-*.txt`

## 6. 未关闭问题

- Mid 档位一次提交前遇到 QEMU 基线 `mm/slab.c:2984`，不能计为通过。
- `mm/slab.c:2984` 在无 RAMFX 的原厂对照中也出现过，属于 QEMU/索尼内核组合下的环境性问题；出现时应保留日志并重试，不把它归因于某个菜单操作。
- setter 是否导致跨重启持久化、`0x1100` 是否联动、真机 ARW 编码和连拍帧率均需独立验收。
- QEMU 菜单可见、getter 读回或内存写入成功都不等于真机出片/录制验证。

## 7. IMLOG 采集

`navdriver.py` 的 `IMLOG` 命令经串口读取 guest `/tmp/im.log`，要求收到完整定界后才生成正文，并保留原始回包。等待 `NAVLOOP_START` 并在帧中确认 RAMFX 高亮后：

```bash
bash ramfx/menu-back-probe.sh "$RUN"
bash ramfx/menu-back-collect.sh "$RUN"
```

两个脚本必须显式指定同一个 run，不自动选择最新目录。异常监视器、缺失按键边沿、空日志或超时都会中止采集。


## menu-next-plan.md

# RAMFX 菜单 v2（两级 pseudo-三级）实施记录与测试预案

## ✅ v2 测试通过（2026-12-11，run ramfx-native-20261211-093347-5a1M）

**全部主假设成立**，lazy visibility / 位置槽位 / 状态机 一次通过：

- CAT 页正好 4 行（frame-005），DOWN 光标正常移动（frame-006）
- ENTER Burst Settings → BURST 6 行，`Drive: Single *` 正确标记当前值（frame-007）
- 叶级 MENU → 回 CAT 4 行（frame-008），why=shortcut2
- ENTER Creative Looks → LOOKS 5 行，`Looks: Stock *` 初始正确（frame-010）
- ENTER FL2-FL3 → imlog `FX30_RAMFX_LOOK pack=1 engine=stub`，列表关闭回父页（frame-012）
- 重进后 `*` 已移到 FL2-FL3（frame-016）——状态持久 + 标签快照正确
- 再选 Stock → `pack=0 engine=stub`，全程零崩溃零异常

imlog 关键序列：`CONFIRM slot/level/action/value` → `LEVEL=N why=open count=N` →
`REFRESH flags=0x1` → `RETURN phase=request/leave` 全部符合设计。
注意：count 日志值是 level_count（CAT 曾 4/BURST 6/LOOKS 5），与枚举槽位数 6 无关。

## v3 变更（2026-12-11，用户反馈）

- **去掉全部 Back 行**——MENU/LEFT 已逐级返回，Back 行冗余。新行数 CAT=3 RAW=3 BURST=5 LOOKS=4
- **artifact 改名 `ramfx.so`**（原 wildcard-fx30.so 是模仿 wildcard 加载方式的历史遗留）
- 构建哈希 b2a6a19df6ed0d0a6f716cd040413b5af57fcce9f561f72aa31afe44f783289d

## 已实现（native-menu.c，构建哈希见交付时日志）

**位置槽位制状态机**：6 个固定槽位（索引 0-5，全落在 stock 表覆盖位内），
4 个 level（CAT/RAW/BURST/LOOKS）。行枚举永远 6 槽静态，level 切换重写：
- 每槽 paint_rows 可用性谓词（raw_available/burst_available/always）
- action_text 标签快照（含 * 当前值标记：RAW/Burst 读原厂 getter，Looks 读 RAM cur_pack）
- descriptor+0x44 count 恒为 6

**行集**（v3 起无 Back 行）：
```
CAT:   RAW Settings / Burst Settings / Creative Looks
RAW:   Lossless / Compressed / Uncompressed
BURST: Hi+ / Hi / Mid / Lo / Single
LOOKS: Stock / FL2-FL3 / Fujifilm / Leica  —— CP 引擎为 weak 桩
```

**语义**：ENTER 分类行→进 leaf；叶级 MENU/LEFT→回 CAT；CAT 级 MENU/LEFT→
关列表；叶行 ENTER→原厂 setter（Looks 调 ramfx_apply_look_pack 弱符号桩）→关列表。

**关键机制与假设**：
1. 可见性 trampoline：slot_visible_N 读 level_count[cur_level]——若原厂在 paint 时
   lazy 求值（大概率，亮灰 availability 已实证 lazy），隐藏槽不占位、切换即正确
2. 文本位置映射：set_text 对 ACTION_RID+i 与 stock_rids[0..5] 都按槽位查 action_text——
   光标解析线程（绕过线程局部替换）走到 stock rid 时位置语义仍正确
3. force_repaint：捕获原厂 refresh 末次 flags，切换后主动调一次（若崩溃/无效则靠
   事件后自然重绘，日志可分辨）
4. 未回归项：memset(+0x2b,1,9) 亮行、SCREEN_NONE、preimage 九项、GOT 钩子原样

**已知风险与退路**：
- 若枚举与可见性都是构造时缓存 → 切换无效（画面不动）。退路=close+重进：
  ENTER 分类行时设 pending_level 后 close_list，list_ctrl 重进时消费 pending_level
  代替复位 CAT。实现量小，测试证伪后再上
- 隐藏行可能仍占光标位（原厂谓词语义未知）——表现为 DOWN 键「卡住」，同样待测试

## v3 回归要点（下次开机验证）
1. 进 RAMFX 应见 **3 行**分类页（无 Back）
2. 叶级 MENU 逐级返回语义不变
3. RAW 路径实测（v2 测试未覆盖 RAW Settings 内部）


## Quick3.md

# Quick Test 3

Test 2 真机反馈：50p 两帧报错、5.7K 定格均未改善。Reset 出现 CL reset failed，未记录当时的滤镜状态。Quick Test 3 只改操作和恢复路径，未修改解码器。

打开 RAMFX-Menu.cmd，4 校验、5 导入、6 清理 Quick Test 3。旧包保留，旧残留必须指定原包清理。切换包前冷启动，不叠加。

在 Still 选 Video Mode 下的 OG 规格，焦点跳到回放开关。需要回放时按一次确认，再切 Movie。同规格开关回放无需切 Still。退出 OG 时在 Still 选 Standard，同时关闭回放。System 下的 Reset Effects 还恢复风扇和滤镜，保留 RAW 和 Drive 偏好。恢复失败按提示处理，已恢复的步骤不会自动重做。

模块 cec7d5ebe18dbadf47ee790aa1d357738a72a5708b2ec1b69d12eef9880594fe
触发器 6481aac2fc1c6619c72298ea6ace68303012e23f1789bb1ccb74173b1ed0dcf6


## RAMFX-CONTINUATION-PROMPT.md

# FX30 RAMFX 项目续接提示词（2026-12-21）

你正在继续维护 `E:\ProgramProject\Builder\fx30-fw-search` 中的 Sony ILME-FX30 6.01 RAMFX 项目。先阅读仓库 `AGENTS.md`。当前只处理 `ramfx/`，不得修改、构建或验证 `pilot/`，除非用户明确切换线路。

## 项目目标

RAMFX 是内存运行时菜单和补丁实验。USB 服务投递会临时写入服务分区，不能宣称整个导入过程零 Flash 写入。菜单、hook 和补丁驻留在 `im.elf` 运行内存。真机冷启动会清除 RAMFX。

保持以下菜单功能完整。

- RAW Settings
- Burst Settings
- Creative Looks
- OG Playback
- Video Settings
- Version
- Reset RAMFX

## 已确认真机事实

- FX30 固件 6.01，RAMFX 真机导入成功。
- 4K OG 25p 完整录制和机内回放正常。
- 5.7K OG 录制曾经成功，不能把它当作没有成功记录。
- 4K OG 50p 回放目前表现为点击后显示两帧，然后报告文件错误。
- 5.7K 回放可显示预览图，但随后画面定格。机身仍有响应，尚未证明是整机死机。
- 机内回放前必须先启用 4K OG。若从 Stock 直接进入回放，会出现上下黑边和内容压缩。
- 真机已确认 `AVDEC8K: On *` 和 `OG geometry *` 可以写入并读回。
- PAL 4K OG 25p 正常。NTSC 4K OG 和 NTSC 5.7K 尚未真机验证。
- 不能把 PAL 结果外推到 NTSC。

## 当前重要判断

- 4K OG 25p 是稳定基线，后续不能破坏。
- 当前 AVDEC8K 是 A7 IV 8K 解码通道移植，只证明了 4K OG 兼容路径。
- A6700 参考资料明确记录其 5.7K 片段不能机内回放，不能直接套用为 FX30 5.7K 解码方案。
- 5.7K 需要独立的解码缓冲区、分配器、片型选择和退出路径研究。
- 当前 pbaspect 将 3:2 素材归入普通 UHD 比例类别。必须先启用 4K OG 才能避免压缩，不能声称已经彻底修复显示几何。
- 仓库中的 `50p_relink` 仅适用于 FX30 6.00，不能移植到 6.01。6.01 应使用自身 L19 设计。
- 50p 两帧后文件错误应独立研究 50p 片型、解码缓冲和持续帧状态机。

## 当前菜单行为

- Still 下可预设 Movie 的 File Format、Resolution、Codec、Frame Rate 和 Quality。调用原厂 setter，并进行读回和失败恢复。
- Still 下启用 OG 后切换 Movie，原厂 Movie pipeline 才会接管。不要在回调里强制切换 Movie。
- `Prepare OG Playback` 会在 Still 下依次准备 4K OG、AVDEC8K 和 OG geometry，显示 `OG playback prepared`。用户随后手动切到 Movie。
- `Reset RAMFX` 会按顺序关闭回放补丁、恢复 OG Stock、关闭 OS、恢复 CL Stock、RAW Uncompressed 和 Burst Single。
- Playback 菜单在非 4K OG 状态下应提示 `Enable 4K OG first`。

## 当前源码重点

- `ramfx/modules/menu/native-menu.c`
- `ramfx/modules/menu/og4-playback.c`
- `ramfx/modules/menu/avdec8k-test.c`
- `ramfx/modules/menu/pb-geometry.c`
- `ramfx/modules/menu/pb-geometry-write.c`
- `ramfx/modules/menu/pb-data.h`
- `ramfx/modules/menu/pb-exact.h`
- `ramfx/modules/menu/og4-profile.c`
- `ramfx/modules/record-setup.c`
- `ramfx/modules/og.c`
- `ramfx/tools/playback601.py`
- `ramfx/tools/test-playback.c`
- `ramfx/tools/test-full-package.py`
- `ramfx/OGPLAY-601.md`

## 已完成的静态验证

- Playback 数组容量从固定 4 修复为按最长站点表容量，覆盖 5、4、10 个站点。
- AVDEC8K 逐字写入、读回、故障注入和回滚测试通过。
- Geometry 62 个字、124 次故障回滚测试通过。
- FX30 6.01 原始 av-cam 二进制的 270 组尺寸分类测试通过。
- `python ramfx/tools/test-full-package.py` 通过。
- GLIBC 最高版本为 2.17。
- QEMU 曾在首个原厂 guard 字节处返回 `PB-E04 @115000`，用户要求停止继续 QEMU，因此后续以静态和真机测试为主。

## 当前完整真机包

目录为 `ramfx/real-camera-package-ogplay-still-601/`。

- 主模块 SHA-256 `c96418aced2f444fb779e57619609a85bb1728fc14a0ebf06603646cd8f75876`
- 触发库 SHA-256 `29a2aba8205032c6c85b189c83710614ccb511b3bad0340cbe3df5bca210ad39`
- 分片大小 61440 和 59864 字节
- `fx30.py` 默认指向此包
- 已成功投递真机，分片读回、触发器加载和清理均通过

## 构建命令

在 WSL Ubuntu、原生 ext4 路径中执行。构建前按用户要求完整重启 WSL。

```bash
wsl --shutdown
sleep 10
RAMFX_CL_RB_TEST=1 RAMFX_PB_EXACT=1 bash ramfx/build-r7-chunked.sh /path/to/qemu/output/dbg7 /tmp/ramfx-package
python fx30.py load-ramfx-chunked --dry-run
python ramfx/tools/test-full-package.py
```

真机投递前必须确认相机为 ILME-FX30、固件 6.01、MSC 模式，并先冷启动清除旧 RAMFX。不要自动上传，除非用户明确授权。

## 下一步优先级

1. 保持 4K OG 25p 回放不变。
2. 定位 4K OG 50p 两帧后文件错误的片型和解码状态。
3. 研究 FX30 6.01 的独立 50p 回放路径，不能使用 6.00 relink。
4. 研究 5.7K 独立解码分配和退出路径，不能继续扩大 4K AVDEC8K 补丁。
5. 分别验证 PAL 和 NTSC，不能互相推断。
6. 继续保留 Reset RAMFX 和 Still 预设 Movie 参数。
7. 每次真机修改前保存当前可回退包，记录模块和触发器 SHA-256。

## 交付纪律

每轮汇报实际发现、是否证实根因、修改文件、静态测试结果、真机结果、包 SHA-256、分片数量、尚未验证功能和恢复方式。不要把菜单显示、补丁读回或预览图显示宣称为完整解码成功。


## RAMFX-HANDOFF.md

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

[版本交接与快速验收](../../docs/14-version-validation.md)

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


## service-chunked-upload.md

# RAMFX 服务通道分段上传研究（静态，2026-12-13）

## 结论

现有 `SET_FILE2` 一次写一个完整文件；`/tmp/jiritsu/libJit.so` 写完即触发
`dlopen()`。因此不能把大 `.so` 切片后反复写到这个路径，期望相机自动追加。
可行的候选架构是**先上传数据分片，最后上传小型触发库**。这仍需在 FX30 6.01
上验证普通文件的写入和读回；当前没有真机分段上传成功证据。

## 已知链路与限制

- 当前 RAMFX runner 在 `tools/fx30_ramfx_menu.py` 拒绝超过 65,520 字节的
  `ramfx-menu.so`；该阈值取自 CT6 的单次 Erlla 上传包上限。63,520 字节
  是 R6 的构建大小，距离上限还有 2,000 字节。
- CT6 发出的写请求是 `SET_FILE_PATH` (`0x400f`) 选路径，接着
  `SET_FILE2` (`0x4010`) 发送 `00 ff 00 + 全部文件内容`。现有 guard
  只允许一次写入、唯一预置 SHA-256 和固定的 `libJit.so` 路径。
- CT6 模拟器把 `SET_FILE2` 建模成整文件替换；仅写入 `libJit.so` 时
  才执行加载。这是模型行为，不能替代 FX30 6.01 实机验证。
- 已有 A6700 Jiritsu 客户端先写 `stage.so`，读回 SHA-256，再写
  `libJit.so` 触发执行；它证明相近通道存在多文件流程，但仍不是 FX30
  的实测结论。
- `/tmp/jiritsu` 在服务 flash 分区。分段方案会增加临时 flash 写入量；
  `/tmp_wbshd` 是用于组装模块的易失 RAM 盘。

## 候选协议

1. 主机预检相机型号、固件版本、当前 `libJit.so`、结果文件和所有预定分片名。
   遇到未知残留时停止；每个分片名、长度和 SHA-256 都固定在本次清单中。
2. 将完整 `.so` 分成不超过 60 KiB 的分片，按序写入
   `/tmp/jiritsu/ramfx-00.part` 等固定名字。每片写后用 `GET_FILE2`
   读回并比较长度和 SHA-256；任一失败，不发送触发库。
3. 发送不超过 65,520 字节的小型 `libJit.so`。其构造函数只在
   `im.elf` 中运行：按清单读取全部分片，在 `/tmp_wbshd` 组装完整
   ELF，校验总长度及嵌入的完整 SHA-256，再 `dlopen()` 组装文件。
4. 完整模块沿用当前构造函数的 appFw preimage 校验、安装与自引用 pin；
   小加载器读取完整模块写出的 `install PUBLISHED` 结果后，才报告成功。
   `dlopen()` 同步返回后，可删除组装文件；完整模块已经完成自引用。
5. 主机读取结果，随后先删除所有分片并逐个确认，再删除
   `libJit.so` 并确认。任何异常都尝试清理所有本次已知文件；中断后的
   下一次运行按 SHA-256 检查残留，绝不覆盖未知文件。

## 实现边界

- 修改 RAMFX 自己的 runner 和 guard：允许清单内的多次 `SET_FILE2`、
  对每次写入绑定路径、长度与摘要；继续拒绝其他路径和未列出的请求。
  不修改 `pilot/` 或上游 CT6 权威文件。
- 小加载器只负责组装、SHA-256、`dlopen()` 和结果报告。完整模块自身
  仍负责原有菜单安装与 pin。必须确认两级 `dlopen()`/`dlclose()` 下
  已安装菜单在外层返回后继续存活。
- `GET_FILE2` 每片读回需验证相机实测返回长度；60 KiB 只是预留
  包头空间的候选分片大小。相机端分片数量、总大小、服务分区剩余空间
  也要设置上限，防止清单或路径异常造成无界写入。
- 删除 `libJit.so` 后是否导致服务分区卸载，现有同族调查有过记录；
  因此先删分片，再删触发库，并在实测时确认 FX30 6.01 的挂载行为。

## 验证顺序

1. 纯 Python 模型验证：多片正常传输、片段丢失/篡改、短读短写、重复
   和乱序、已有未知文件、中断恢复、删除失败均不能触发安装或覆盖。
2. QEMU 服务生命周期验证：小加载器组装后的完整 `.so` 报
   `install PUBLISHED`、`pin self-reference+nodelete`，外层 `dlclose()`
   后菜单仍可用；失败时无菜单发布且 RAM 盘组装文件被清理。
3. FX30 6.01 真机先做普通分片文件的写入、读回和删除验证；确认
   `libJit.so` 未写入时不会触发执行，且清理后无残留。之后才试完整
   加载流程。真机验证需单独安排，不能由模拟结果替代。

## 暂不采用的捷径

- 提高 `LIB_MAX`：这里只是客户端限制；相机服务缓冲和 USB 处理上限
  没有实测，不能据此断言大包可用。
- 对 `libJit.so` 连续写片：现有命令按整文件写，且每次写完即尝试加载。
- 把几个独立 `.so` 逐个触发：适合真正独立的功能模块，不能自动解决
  一个大 ELF 的段、重定位和初始化依赖。

## 静态来源

- `tools/fx30_ramfx_menu.py`：`verified_lib()` 的 65,520 字节检查。
- `reference/fx30-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check/ct6_level1_run.py`：
  `LIB_MAX`、`rules()`、`Guard`、`body_run()`、`SimCamera._handle()`。
- `reference/wildcard/runner/third_party/firehydrant/jiritsu.py`：
  `Channel.run_module()` 的 stage 写入、读回、触发顺序（A6700）。
- `reference/fx30-senser-map/docs/07-jiritsu-breakthrough.md`：
  服务分区 flash 与删除后卸载的同族记录。
- `ramfx/modules/menu/native-menu.c`：当前服务构造函数的自引用 pin。


## Test4-50p.md

# Test 4 回放与 5.7K 50p 离线验证

真机反馈为 4K OG 50p 正常速度播放约一两秒后失败，加速播放看起来正常。尚无快放实际解码帧数或设备错误日志。不得把快放直接等同于只解 I 帧。

| 文件 | 总帧数 | I / P / B | 关键帧显示间隔 |
|---|---:|---|---|
| C0576，4K 25p | 144 | 12 / 36 / 96 | 0.48 s |
| C0577，4K 50p | 72 | 3 / 21 / 48 | 0.48 s |
| C0578，4K 50p | 144 | 6 / 42 / 96 | 0.48 s |
| C0580，5.7K 25p | 144 | 12 / 132 / 0 | 0.48 s |

按显示顺序检查全部帧时间戳，六段均连续。C0578 的关键帧位于 0.04、0.52、1.00、1.48、1.96 和 2.44 秒。C0577 仅长 1.44 秒，不适合区分接近片尾和持续解码故障。5.7K 样片没有 B 帧，单一 B 帧故障无法解释两种现象。

下一组对照建议固定机位、PAL XAVC S 4K 50p、相同场景，分别录制至少 10 秒 Standard 200M、OG 200M 和 OG 150M。150M 同时改变色度、位深和码率，结果不能单独归因于带宽。保存首个错误、能否退出、音频、复现时间。不要在录制中切换模式。

## 5.7K 50p

运行 python ramfx/tools/test-og57-50p.py。FX30 6.01 av-cam 的匹配循环从 0x224578 到 0x2246e0。输入为从表构造的普通请求，不代表传感器已发出这种请求。验证原厂 UHD 50p、现有 5.7K 25p 对照、50p 拒绝、仅尺寸修改、再模拟 25p 描述符的双核和预测字段。测试在独立 Unicorn 内存运行，无可部署输出。原 50p 的 profile key 保留，尚未适配其对应的编码配置。

目标每秒 1,105,920,000 像素，比表中 3840×2160 119.88p 或 7680×4320 29.97p 的约 994,333,000 高约 11.2%。这些条目可能休眠，不能当作硬件上限或能力证明。完整读出时间需满足 20 ms 帧周期，仍需确认传感器行时序、缩放输出、双核吞吐、参考帧和码流缓冲、文件时间基。保留真机 25p 限制。

## 用户补充和固件回调验证

用户确认 50p 正常速度时出现文件错误，可以退出。尚未确认是否为 C0577 或 C0578。运行 python ramfx/tools/test-pb-error601.py，在 6.01 libmpr 镜像中对两个独立入口各执行 7 个状态，外部调用由夹具记录。

- RecvCallbackDecodeError 记录 0x2313/0x160，通知参数为 2，再记录 0x2313/0x16f。
- PlayingMovieErrorCb 记录 0x2313/0x4a0，状态 1 调用准备阶段停止，2 至 5 调用播放中停止，最后记录 0x2313/0x4af。两个回调是否在同一次故障中发生，仍需真机事件记录。禁止吞掉错误回调继续解码。

5.7K 50p 的第二轮离线测试已覆盖全部 7 个 AVC 配置的三处尺寸、双核布局字段和 M=1 一致性，保留 50p 的 GOP 24/48 与码率。Level 仍为原 4K 50p 的 5.2，不能据此部署。尚未生成真机载荷。


## test-plan.md

# FX30 RAMFX 验收方案

范围：FX30 6.01 QEMU 中的独立 RAMFX 原生菜单、RAW 主槽和 Burst 设置链。QEMU 只验证导航、按键、getter/setter 读回和副作用；真机出片、连拍帧率和持久化必须单独验收。

## 1. 固定基线

- 固定 QEMU 构建、原厂 `appFw.so` / `cpapp-b.bin` SHA-256、内核、DTB、命令行、测试卡内容、preload 和环境变量。
- 每轮使用独立 initrd 和测试卡副本，保留原件；记录实际装载内容，不只记录脚本参数。
- 每个新实验完整重启 WSL、单实例运行。保存 `console.log`、`navdriver.log`、关键帧及哈希、`imlog` 和主机时间线。
- 一次只改一个变量。可疑差异做 A/B/A 复验；候选配置至少三次独立冷启动。
- 不把 guest `/proc` 扫描放在正常路径。出现异常监视器、按键未消费或超时即停止重放并保留现场。

## 2. 启动和原厂对照

启动通过必须同时满足：

- shell 发出的唯一 nonce 命令返回完成标记。
- 帧不是 QEMU 占位图。
- 输入桥消费按下和释放两个边沿。
- 能打开、关闭并重开原厂菜单。

`FX30_GUEST_READY`、`FX30_SESSION_APP_STARTED`、`NAVLOOP_START` 和 QEMU PID 都不单独算通过。

原厂对照用于区分环境崩溃和菜单问题。`mm/slab.c:2984` 已在无 RAMFX 的对照中出现；同类失败不能直接记为 RAMFX 失败，但也不能把幸存运行当成稳定性证明。

## 3. 原生菜单验收

`--native-menu` 至少需要验证：

1. RAMFX 入口只出现一次，且在 `44/56 操作カスタマイズ` 中可见。
2. ENTER 进入正确子页；行数、颜色、帮助和底部按键提示符合 `0x276` 普通列表。
3. 上下键移动，`*` 正确表示进入时的当前值。
4. MENU、LEFT 和 `Back` 行只返回，不调用 setter。
5. 返回后父页焦点正确；重复进出至少十次，相邻原厂条目行为不变。
6. 三次独立冷启动复验。

只有入口可见但工厂未返回、返回不写日志或帧无变化，均判失败。

## 4. 功能项验收

| 功能 | QEMU 验收 | 仍需真机验证 |
|---|---|---|
| RAW | Lossless/Compressed/Uncompressed 逐项 ENTER；检查静态照片模式和主槽上下文；getter 读回等于请求值；取消不写 | ARW 编码、位深、可解码性、文件体积和跨重启状态 |
| Burst | Hi+/Hi/Mid/Lo 与 Single 逐项验证；Drive 只在 Single/Continuous 间切换；读回不一致时恢复先前值 | 实际帧率、缓冲、写卡影响、`0x1100` 联动和跨重启状态 |
| Creative Look | 未启用；先只读确认活动 CP 记录和刷新点 | 固定曝光/白平衡/光源下的色卡对比 |

当前缺口：Mid 尚未完成无崩溃提交复验；`0x1100` 联动未动态确认。

## 5. 持久化和回滚

RAMFX 菜单和 hook 是 RAM-only，但 RAW/Burst 功能项调用原厂 setter，设置本身可能按原厂路径持久化。验收时必须：

- 记录进入前 getter 值。
- 测试后改回进入前的值并读回确认。
- 检查是否发生非预期的固件、PDT/BK4 或 SD 配置写入。
- 不把“进程重启后 RAMFX 消失”当作设置已经恢复。

## 6. 放行标准

明确区分：

- `boot_verified`
- `native_menu_verified`
- `runtime_state_verified`
- `device_output_verified`

前三项可由 QEMU 证据支持；`device_output_verified` 必须来自真机样片/录制和独立解析工具。没有稳定 UI 基线时不做功能验收；无法证明安全回滚的功能不得标记为可用。


## wildcard-native-port.md

# Project Wildcard 原生菜单与 FX30 6.01 移植

上游对照为仓库内的 Project Wildcard a6700 v2.00，提交 `87605a3ab6db1147ef328107d0e9024d75d9814d`。FX30 对照为现有 RAMFX。菜单显示、功能生效和载荷装入是三个独立验收点。

## Wildcard 如何使用索尼原生菜单

1. **复用模板。** `install_og_menu_ui()` 校验原厂 GOT 指针、各目标组的行数及空行。它复制菜单表、页面表、访问器虚表和几种描述符，构造 Wild Shooting、Wild Looks、Wild Setup 的父项与子项。
2. **注册和发布。** 使用固件自己的插入函数把描述符注册进非设置项红黑树。按钮和文字处理先就位，然后发布克隆的页面表，最后替换菜单表指针。GOT 写入有旧指针检查和写后读回，发生在相机应用的进程映射中。
3. **继续使用原厂渲染和控制器。** 自定义 RID 经 `TextSprite::setString` 转为字符串，名单外的 RID 交回原处理。确认与返回由原厂列表控制器发起，钩子按当前页面和行处理 Wildcard 的动作；文字也可随功能状态更新。

源码见 [菜单安装与发布](../../reference/wildcard/src/a6700_og_menu_ram.c#L2376) 和 [RID 文本分派](../../reference/wildcard/src/a6700_og_menu_ram.c#L2052)。

## FX30 已有对应实现

| 环节 | FX30 6.01 的实现 |
| --- | --- |
| 描述符查找 | FX30 使用 `gid` 索引的指针数组，另有并行状态表，只覆盖 `0x4b8` 个槽。RAMFX 用原厂范围内的空非设置槽 `0x4b7`，复用列表的行 token。a6700 的 `0x535/0x537/0x539` 超出 FX30 状态表范围。 |
| 原生页面 | 复用原厂 `0x276` 列表工厂，并包装视图、控制器和设置展示逻辑。列表在分类与行页间切换时按位置更新内容。 |
| 发布 | 校验组头、空行、页面工厂、虚表、GOT 和原厂 RID。初始化描述符和依赖后，填入 `Operation Customize` 的空行，最后用原子存储把可见行数从 12 改为 13。 |
| 安装时机 | 预加载模块在 `im.elf` 解析 `Application_System_Init` 时执行安装。服务模块不再依赖该事件：在运行中的 `im.elf` 内从 `/proc/self/maps` 定位 appFw，按固定偏移验证锚点并直接安装。 |

当前实现见 [native-menu.c](../modules/menu/native-menu.c#L621) 和 [FX30 菜单结构](menu-investigation.md)。

## 菜单内存与功能状态

- **菜单本身在 AP 进程内存。** 标签、描述符、页面工厂和按键分派随该进程的生命周期结束。FX30 的 RAW/Burst 动作调用原厂 setter，设置可能走原厂保存路径，需要单独归位并验证。
- **Creative Look 实际成像在 CP。** Wildcard 的切包通过 DMA 改写并读回 CP 的描述符、Gamma、Chroma、Lmat 和稀疏索引。FX30 已有 Lmat 和索引证据，切包的上机验证还需要 FX30 自身活动槽、数据及刷新时机。QEMU 中显示新标签或读回系数只覆盖各自的验证点。[Wildcard 色彩引擎](../../reference/wildcard/src/a6700_looks_pack_ram.c#L641) · [FX30 色彩取证](evidence/cl1-cpapp-recon.md)
- **OG/超采分别验收。** RAMFX 的菜单和 AP 参数读回属于本线，录制引擎和样片按独立 Pilot 记录验收。[RAMFX 交接](RAMFX-HANDOFF.md)

## 真机入口查证

- **同机型、同固件已有一次性 USB 服务载荷实证。** 上游记录核对了 FX30 6.01 的固件版本和历史实机执行。公开 Open Gate 套件另有 6.01 实拍记录。服务会话会暂存文件，完成后清理，记录中的功能补丁作用于 RAM。[FX30 上游取证](../../reference/fx30-qemu/report/2026-11-04-fx30-libjit-wbi/README.md) · [6.01 真机测试](https://github.com/ArcaneLantern/fx30-open-gate-test/issues/24)
- **服务载荷已实现晚期装入与驻留。** 构造器校验进程名、appFw 映射和固定锚点；安装前先对自身路径再次 `dlopen`，成功安装后再取得 `RTLD_NODELETE` 引用。外层服务加载器随后的一次 `dlclose` 不再决定菜单回调寿命。
- **暖启动是独立变量。** FX30 上游记录显示 WBI 中包含旧 AP 页面。即使进程或设备重启，也要用实际映射和模块自身日志确认新模块已被消费。ZV-E10 已有因暖启动恢复而跳过预加载的公开个案，该机的结论只作旁证。[ZV-E10 暖启动个案](https://github.com/nolan2628/ZVE10-Plugin/issues/5)

## 真机首轮验证

**当前交付状态。** [ramfx-menu.so](../prebuilt/fx30-6.01/ramfx-menu.so) 已是服务模式载荷，SHA-256 `5688d31cabc6f41e9521326eb39bb1db777afad2c0c078fcd19140f7fcb1936e`，38024 字节，所需 GLIBC 符号版本最高为 2.17。`tools/fx30_ramfx_menu.py` 复用 CT1/CT6 认证、guard、单次写入、同会话删除和结果回读；`python fx30.py load-ramfx --dry-run` 只做离线校验，真机执行必须显式 `--go --firmware-shown 6.01`。

严格零 flash 写入仍不可能：服务通道必须把载荷临时写成 `/tmp/jiritsu/libJit.so`，该路径在服务分区 flash 上；runner 会在同会话删除并识别中断残留，但不能改变这次临时写入的事实。菜单、hook 和 puremem 监视线程本身都在 `im.elf` RAM 中。

| 步骤 | 通过条件 |
| --- | --- |
| 固件和会话身份 | 确认 ILME-FX30 6.01。对原厂 `appFw.so` 运行 `python ramfx/tools/inspect-menu.py PATH_TO_APPFW`，接受原厂哈希和菜单锚点。 |
| 首次安装 | 服务结果文件报告 `install PUBLISHED`、`pin self-reference+nodelete`、`process im.elf`。遇到 `REJECTED` 保留完整 reason。 |
| 菜单导航 | Setup → Operation Customize 中出现 RAMFX。进入 RAW Settings 和 Burst Settings，用上下键、MENU 和 LEFT 导航，检查退出、重进及相邻原厂菜单。首轮只打开子页和移动高亮。 |
| 恢复对照 | 结束临时加载会话并冷启动，确认 RAMFX 入口消失，原厂菜单正常，基线设置一致。 |
| 后续功能 | 菜单通过后，RAW/Burst 每次仅验一项。记录切换前和读回值，恢复原值，再以 ARW 样片或实测连拍验收。 |

既有 QEMU 证据覆盖入口、进入、返回、重进，以及 RAW `5→1→0→5` 和部分 Burst 档位读回。2026-12-13 新增两项决定性 QEMU 证据：`--native-menu-late` 在 `Application_System_Init` 20 秒后发布，菜单仍可进入并处理事件；`--service-qemu` 对真实服务载荷执行 `dlopen`→constructor→外层 `dlclose`，结果 `install=PUBLISHED pin=self-reference+nodelete`，外层关闭后仍能进入列表并到达 `VIEW_READY`。这验证了晚期发布和 `dlclose` 后回调存续。日志见 [晚期发布](evidence/native-menu-late-imlog.txt) 与 [服务生命周期](evidence/service-qemu-dlclose-imlog.txt)。用户随后报告一次真机 USB 服务导入成功；该报告尚未以仓库内 manifest、画面照片或逐项功能验收独立复核。

## 2026-12-24：RAMFX WSL 正式分包完成

- 在 WSL Ubuntu 原生 ext4 的 `/root/ramfx-src` 中完成 AArch64 RAMFX 正式构建。
- `build-package.sh` 已成功生成正式分包：主模块、3 个 `ramfx-00/01/02.part`、`ramfx-trigger.so`、`manifest.json` 及校验文件均齐全。
- 正式输出目录：`/root/ramfx-build/formal`
- `ramfx-menu.so`：125432 bytes，SHA256：
  `e578d695e276dbb816c964e00d57ef0cd068fd0bb5fa1e72b354c3baec2ad4da`
- `ramfx-trigger.so` SHA256：
  `6d4d0a58a675260586d8825bf637241f04216d6b34da6adf2746ca8d016c42c2`
- `ramfx-trigger.so` 已包含主模块 SHA256，分包完整性检查通过。
- AArch64 ELF 最高 GLIBC 版本为 `GLIBC_2.17`，符合 FX30 目标环境。
- High ISO NR 已随正式模块进入分包；本次记录的是 WSL 编译/分包通过，不等同于 QEMU 回归或真机出片验收。

## 2026-12-24：fx30.py 正式预编译包更新

- 已将 WSL 正式分包同步到 `ramfx/release/fx30-6.01-ramfx-formal/`，该目录即 `fx30.py` 默认使用的 `FORMAL_RAMFX_PACKAGE`。
- 已更新 `ramfx-menu.so`、`ramfx-trigger.so`、SHA256 文件及 `ramfx-parts/` 分片清单。
- High ISO NR 已包含在该预编译模块中：High / Normal / Low / Off。
- 已执行 `python fx30.py load-ramfx-chunked --dry-run`，分片加载流程通过，模拟加载 1 次，残留 service 文件为 0。

## 2026-12-24：OG + Proxy 1920×1280（3:2）几何调查（未完成，不可部署）

目标：OG（4K 3840×2560 / 5.7K）下 Proxy 由 1920×1080（16:9，纵向压缩）改为 1920×1280（3:2），且 Stock+Proxy 仍保持 1920×1080。仅 ramfx 研究，未改 pilot。

stock 镜像身份（均从 `qemu/firmware/fdat.bin` 提取并 sha256 复核一致）：`cpapp-b.bin` `2877ba56…`、`av-cam.bin` `35a17d2d…`、`libmpr.so` `2ba4e927…`。CP VA=文件偏移+`0x108000`；CP 的 `0x155d000` 区在文件之外，是运行期 BSS，静态文件里读不到表值。

已解出的静态事实：

- **CP movie size table**：由 `0x4644bc` 运行期写入 `0x155d3bc`（表首 `0x155d40c`，8B/项）。条目 3..16 的 (w,h,memid) 逐条解出，与已知 OG 主记录补丁一致：条目 7=`0x155d444`=(3840×2160, mem 0x2d9)，改高即 2560。条目 0/1 由配置字节 `[0x15ce452]`（`r5=0x15ce412`,`+0x40`）经 `tbb` 选择：一个分支是 1920×1080 / 1440×540（16:9），其余是 3:2 族 1024×682 / 1280×854 / 1600×1066 / 2048×1364（mem 0x296），另有 640×480。**该表没有 1920×1280，且不是 Proxy 专用。**
- **尺寸类读取器 `0x480a36`**（`tbh`，按 `[r6+0x7c]` 分类）解出 case→条目：1→3、2→5、3→7、4→9、5→11、6→15、7→17、8→21、9→19、10→23、11→25、12 走兜底；条目 13（`0x155d474`）无任何分类指向。此路径服务主记录，不选 Proxy。
- **CP Proxy 格式消息**：函数 `0x1a46e8` 构造 msg `0x03242001`，payload `[sp+0x138]`=size_x（halfword）、`[sp+0x13a]`=size_y、`[sp+0x13c]`=format 字节（`strh fp; strh sl; strb r6`，见 `0x1a48ae`）。它读取 `[r8+0x5a0]`/`[r8+0x5a4]`（请求栅格）做映射，例如 (3840,2160)→(3840,2160,1)、(1920,1080)→(1920,1080,1)、(1280,720)→(1280,720,1)，是运行期计算，不是静态常量。
- **av-cam**：Proxy 编码走 `CdSeqCtrlEncProxyIf` 与 `[CdCtrlCore]…ENC Proxy` 系列；识别表/描述符表内无 1920×1280，也无 2W=3H 的 Proxy 行；`stl_aspect` 虽有 `2=3_2`，但那是静态照片 aspect，不是 Proxy。
- **libmpr**：Proxy 几何由 `_ZN3mpr18SetProxyReadyParamE…`（VA `0xcabfc`）从 profile 配置对象（`x19` 的 `+0x784/+0x86c/+0x870/+0x874/+0x868` 等字段）拷贝进 RecAttribute / BufferAreaInfo，非硬编码；Proxy profile 由 `MprIf::GetProxyProfile`（`0x2c6728`）提供。

结论：**Proxy 几何是「CP Proxy 格式消息 + av-cam Proxy 编码器 profile + libmpr SetProxyReadyParam」三处运行期数据链，没有任何单点 1920×1080→1920×1280 的静态 site。未找到可安全 guard/回读/回滚的独立 Proxy geometry site，因此不生成猜测性 CP/AV/libmpr 补丁。** 状态：只放开 OG+Proxy 状态（puremem 已保持 Proxy 不被强制关闭），**未完成 1920×1280 3:2 几何修复，当前无可部署 SO**。下一步需真机上追踪三处实参（CP proxy msg 的 size_x/size_y、av-cam proxy profile key、libmpr SetProxyReadyParam 入参），再定 site。

### 补充证据：为何"照 4K OG 那样改 size table"在此处不成立

枚举 size table 的全部读取者后发现，记录条目是成对使用的（`raw 写缓冲 @+4` / `输出缓冲 @+4`），由 `0x46c7d6` 起的 tbb 按"屏幕/记录类型"选择：

- 4K 主记录：读 **entry6(3840×2160, raw 0x43e) + entry7(3840×2160, out 0x2d9)**——`entry7` 就是 `0x155d444`，故 4K OG 单点改高安全，因为它只服务 4K 主记录。
- HD 主记录：读 **entry12(1920×1080, raw 0x43e) + entry13(1920×1080, out 0x4fa)**（`0x46c814` 分支，`[+0xb4]→[fp+0x330]`、`[+0xbc]→[fp+0x178]`）。
- 另有 entry10(1920×1080,0x43e)/entry11(1920×1080,0x295)、entry14/entry15(1440×1080,0x295) 等成对项。

即 1920×1080 这些条目**是 HD 主记录（含其输出缓冲）在用**，不是 Proxy 专用。若像 4K OG 那样把某个 1920×1080 条目改高到 1280，会把 **HD 主记录**输出改成 1920×1280，直接破坏"Stock/HD 不受影响"的红线，且并无证据表明 Proxy 编码器读的是该条目。因此 **"和 4K OG 一样的单点注入"在这条链上没有安全的落点**：与 4K 情形不同，这里没有"只服务 Proxy"的独立 geometry 条目。

要进一步定位 Proxy 专用 site，唯一不靠猜的办法是运行期取证：QEMU 内开 OG+Proxy，读 CP `0x1a46e8` 实际写出的 size_x/size_y、`0x46c7d6` 分支选择值、以及 av-cam `GetProxyProfile`/libmpr `SetProxyReadyParam` 的实参，再据此定地址。

### 实验性注入（默认不生效、未接线、不可部署）

按用户"允许和 4K OG 一样注入"要求，新增一个与 4K OG 同款 DMA 事务机制的候选模块，**未接入正式构建、未接菜单触发、未真机验证**：

- 源码 `ramfx/modules/camera/og-menu/og-proxy-cp.c` + `og-proxy-sites.h`，导出 `int ramfx_og_proxy_cp(int op)`（op 0=putback/1=apply/2/3=report-only）。
- 只改 CP `0x155d440` 这条 64B 行内 entry11(`0x155d466`) 与 entry13(`0x155d476`) 的高度 u16：stock `0x0438`(1080) → target `0x0500`(1280)；宽、mem id、以及 entry7(4K OG) 全部保留不动。
- OG 门控：仅当 entry7 高度 `[0x155d446]==0x0a00`(2560) 才执行，否则拒绝——保证 Stock+Proxy 仍是 1920×1080。
- pre-image guard（entry11/13 的宽 0x0780、mem 0x295/0x4fa、entry12 raw 0x43e）→ 读-改-写 → 整行读回校验 → 失败回滚。
- 离线自测 `ramfx/tools/test-og-proxy.c`（内存模拟 DMA）全部通过：apply/putback 字节级可逆、OG 门控拒绝、guard 拒绝、写失败不改 CP。
- aarch64 单文件构建通过：ELF64 AArch64 DYN，NEEDED=libc.so.6/ld-linux-aarch64.so.1，最高 `GLIBC_2.17`（dlopen/dlsym/dlclose 已 `.symver` 绑回 2.17）。

状态仍为**不可部署**：该模块尚未并入 `build-camera.sh`、无菜单入口、未在真机执行；且 1920×1080 条目本为 HD 主记录共用，实验激活后可能改变 HD 主记录输出、也未必被 Proxy 编码器采用。必须先做运行期取证确认真正 site，再把同样的守卫注入落到正确地址。

## 2026-12-24：Proxy-HD 提交时机修正（静态验证通过，仍不可部署）

真机反馈：重开关 Proxy 后 OG+PB 行可点，但录像仍是 1920×1080。原因是 OG profile 选择后立即提交 Proxy 修改，此时 cp entry7 的 OG marker 尚未出现（或 Movie 管线重建 CP 尺寸行），patch 被 OG 门控拒绝且之后不再重试。

- `ramfx_proxy_hd_sync(report,applied)`：仅当 `ramfx_og_mode()` 已到 4K/5.7K（Movie 管线成立）才尝试提交；profile 只处于“已准备、待切 Movie”（-3）时静默延后，不写、不报成功。
- 菜单不再因 Proxy 状态读取失败而阻断 OG（unknown 视为 OFF，无需重开关 Proxy）；`record_notice` 对 `OG ready:` 前缀状态行原样显示。
- 4K OG+PB / 5.7K 行在 Movie 内每次点击都强制重试；只有在 64B 行整行读回 1280 后才显示 `OG ready: Proxy-HD 1920x1280`，失败显示 `PXY-RETRY`，门控/校验失败显示 `PXY-GUARD`。
- 静态验证：`ramfx/tools/test-og-proxy.c` PASSED；`RAMFX_OG_PROXY_EXPERIMENT=1` 与默认两套 aarch64 `build-camera.sh` 均通过（GLIBC≤2.17 由脚本强制）；`build-package.sh` 分包通过（module 129536B / trigger 绑定模块 SHA-256）。未做 QEMU/真机运行验证，不改变“1920×1080 条目与 HD 主记录共用、无独立 Proxy site”的结论。
- 真机第二轮反馈“跳了 Check Proxy”。静态解出 `0x1de976c` 只是加锁后 `ldr` 直读 Proxy 设置单元（`adrp 0x8220000 + 0xfe<<12 + 0x344` → `0x831e884`），不是额外门控；`record_notice` 把 `-72`（`get(0x1de976c)!=1`）统一改写成 `Check Proxy` 吞掉了原值。现改为显示真实值 `OG: Proxy=<n> (on/off)`，`OG: ` 前缀不再被归一化。
- 交付包已重建至 `ramfx/prebuilt/fx30-6.01`（`fx30-6.01-og-proxy` 同步为同一份）：module 129536B SHA-256 `272defd7393627f4ff0e705e608984a057c4cb8f9c4e6e06b0792f01f3f7f63d`，trigger 11800B SHA-256 `af513601bf2c7acc8c509abc6ae43927f3b948ba27b699aadefbeca3113291e2`，3 片各 61440/61440/6656B。`python fx30.py load-ramfx-chunked ramfx/prebuilt/fx30-6.01 --dry-run` 通过（simulated loads 1; 残留 0）。真机 `--go` 导入仍需在相机上单独执行并验收。

### 2026-12-24：移除 OG+Proxy HD 实验

- 真机两轮 Proxy 录像仍是 1920×1080，菜单停在 `Check Proxy`；按用户要求撤掉该实验。
- 勘误：前两次重建包在 WSL 命令里 `B=` 变量丢失，实际写到了 `/fx30-6.01`，没有落到 `ramfx/prebuilt/fx30-6.01`；真机导入的一直是 129528B 的旧实验包（`1daecc93…`），所以带 `OG: Proxy=` 诊断的版本并未上机。
- 代码先提交留档（`feat(ramfx): split module sources and add OG+Proxy HD experiment`），随后删除 `og-proxy-cp.c`、`og-proxy-sites.h`、`OG-PROXY-EXPERIMENT.md`、`test-og-proxy.c` 及菜单/构建/puremem 接线；`ramfx_proxy_hd_*`、`PXY-*`、`OG: Proxy=` 诊断全部移除，`record_notice` 恢复原归一化。
- `ramfx/prebuilt/fx30-6.01` 改用引入 Proxy 实验之前的正式分包（WSL `/root/ramfx-build/formal`，2026-12-24 10:54）：module `e578d695e276dbb816c964e00d57ef0cd068fd0bb5fa1e72b354c3baec2ad4da`（125432B，含 High ISO NR，无 `PXY-`/`Proxy-HD`），trigger `6d4d0a58a675260586d8825bf637241f04216d6b34da6adf2746ca8d016c42c2`，分片 61440/61440/2552B，manifest 与重组一致、trigger 已绑定模块 SHA-256，离线 dry-run 通过；`fx30-6.01-og-proxy` 目录已删除。注意：本工作区源码树没有 `iso-nr.c`（High ISO NR 只在 WSL `/root/ramfx-src`），从工作区直接构建无法复现该功能。

### 2026-12-24：WSL 清理与源码同步

- 停掉 11:10 遗留的 QEMU（pid 121，占用约 4GB），清理 `/tmp` 里 403 个 `fx30-qmp-*` 目录、5.1G 的 `/tmp/fx30-fw-search-build` 及本会话的构建副本；`/tmp` 由 7.3G 降到 1.1G，保留 `fx30-camera-root` 作为构建夹具。
- 把 `/root/ramfx-src` 独有的 High ISO NR 实现导回工作区（`modules/camera/iso-nr.c`、`features.h` 声明、`menu-layout.h` 的 `High ISO NR` 行、`menu-actions.c` 的 `ramfx_iso_nr_select` 调用、`native-menu-head.c`），同时用 WSL 的 pre-proxy 版本覆盖 `menu-actions.c`/`menu-recording.c` 等文件，确保无任何 Proxy 代码。
- 同步后 `/root/ramfx-src` 与工作区一致（仅 WSL 侧多一个 `build-camera-head.sh`）。两侧分别构建均复现 release 正式包：module `64924f63052f2878efb162de3046ae826a7ee9316935418d65072bd3cc25102a`，trigger `8a09660ada421080fdc567f7b9ca05ea57dd99edb001b808617924d2c3c55f49`（含 High ISO NR，无 `PXY-`/`Proxy-HD`）。

### 2026-12-24：S16 guard 放行 + 4K OG 全编码

- S16 是 Preview/Screen 计划：原先把预置的代码字节 guard 当硬门控，同页无关字节随编码/模式变化即 `S16 guard mismatch; nothing written`。现在先统计 30 个站点是否整组 stock/target；guard 不匹配但站点整组一致时记录 `guard overridden at page 0x…` 后继续，站点混合/异常仍拒绝写入（返回 -2）。
- 4K OG 解除编码限制：`quality_spec` 在非 5.7K 时返回 `count=0`，`profile` 跳过质量枚举校验；`ramfx_og_quality` 对该情况为无操作。5.7K 仍要求 XAVC HS 4K（format 6、region 1、rate 1），`-73` 文案改为 `5.7K needs XAVC HS 4K`。
- 新包（prebuilt/fx30-6.01）：module `0e4c2b46adf433bcb3bf4586b3e4a66517658e0e5972fe4f7380984f79e0bb38`（125432B），trigger `e3ff7961bf7e31126d934e84f6b390a8e2fb3f57da4c2eb684cc122c799ddf7b`；manifest/trigger 绑定校验与离线 dry-run 通过，含 High ISO NR、无 Proxy 代码，未真机验证。
- 追加（用户决定）：删除 4K OG 的 Proxy 前置检查（`get(0x1de976c)!=1 → -72`）和 `Turn proxy off first` 文案，OG 不再读取/依赖 Proxy 设置；这也是 Proxy-HD 实验反转条件后遗留的矛盾（条件要开、文案要关）。最终包 module `79728e9a43cee7a55380850375719867e561bcd38db833718ae6aeb60c4d19fa`（129528B，分片 61440/61440/6648），trigger `276de53c6556f3d7842c37d387bdfdd2f6d5d8efcc8c8b2caf30b320fb7fd2d0`；manifest/重组/trigger 绑定与 dry-run 全部通过，含 High ISO NR，无任何 proxy 文案。
- 再追加（用户要求“删除编码 HS S SI 限制”）：`mode_block` 与 `playback_record_ok` 不再要求 XAVC S 4K（format 7），4K/5.7K OG 行对任意编码可选；`quality_spec` 对非 XAVC S/HS 的编码返回 `count=0`（HS 仅在 region 1、50p 时保留质量表），`-73`、`Use XAVC S`、`5.7K needs XAVC HS 4K` 全部移除。最终包 module `a2b5acd047d62defede41c7dabe162f05ac976f26f3afc2e70f1764e1a418b48`（125432B，分片 61440/61440/2552），trigger `799f4676ca3ebc69409dac99ea211fa2ecc4b592d2139f3d394f977401d35753`；manifest/重组/绑定/dry-run 通过。HD OS（slot 3）仍要求 XAVC S HD，属于独立功能，未改。
- 三追加：放开 HD OS（`os.c` 与 `mode_block` slot 3 删除 `format!=8 → Use XAVC-S-HD`，region/rate 检查保留）；HS 4K 的 “Check Settings” 根因是 `-75`（质量表不匹配）被空格规则归一化——现在 HS 不再设置质量表（`count=0`），`-75` 文案改为 `OG: select quality`，`record_notice` 对以 `OG ` 开头的原因保留原文。最终包 module `27f7e5fa400d1cd30d6d1f6abc73fc57e7e4e1ada2b26f90ce0432be8eac3c02`（129536B，分片 61440/61440/6656），trigger `98d4c5c59d08b82b6bce69e056c72a596181c08d1a91fcf82098b8f7e90c1065`；manifest/重组/绑定/dry-run 通过。
- 四追加：真机确认 XAVC HS 下开 4K OG 会导致相机重启，因此只对 4K OG 恢复 HS 阻断：`profile()` 在 format 6 且非 5.7K 时返回 `-77`，`mode_block` slot 1 同步拦截并显示 `OG: HS unsupported`；5.7K OG 依赖 HS，不受影响。包 module `943eedafa5176b8d98afbcac06e478477a5b9d7aae5e8d5d770986fa79a9d62e`（125440B，分片 61440/61440/2560），trigger `574347797fdbad3b784c262bcce5028ca10a34c2af415e1146db09b044e01dd3`；manifest/重组/绑定/dry-run 通过。
- 五追加：按用户要求删除 High ISO NR，之后版本不再保留：删除 `iso-nr.c`，移除 `features.h` 声明、`menu-layout.h` 的 `LV_ISO_NR`/`ACT_ISO_NR`/版本页行与计数、`menu-actions.c` 的 `ACT_ISO_NR` 分支。包 module `12ef6dd43bb04127e426cf3501433a3c002f6cb62b1906aabbacd88f4bcee67b`（129536B，分片 61440/61440/6656），trigger `4ef7a02d7544bd14ffc940833bda3ba8ff2f66daeb5460e45533c2fcd2aacd3f`；产物中 `High ISO NR` 计数为 0。
- 六追加（HS 几何实验，未真机验证）：新增 [hs-geom.c](../modules/camera/hs-geom.c)，按参考设计 `ogfile2560_hs_s_fx30_v2` 在 stock `libmpr.so` 上逐字节校验了 6 个候选偏移（`0x2cb13e/0x2cb16e/0x2cb1b6/0x2cb1e6` comb 高 `7008→000a`，`0x21ff68/0x2200a0` MP4 轨高 `060e8152→06408152`），本次只启用 HEVC 三处（comb 行5/行7 + HEVC MP4 高）。实现：扫描 `/proc/<pid>/maps` 找 `libmpr.so`（offset 0 的映射起点），经 `/proc/<pid>/mem` 读改写，写入前要求字节等于 stock、写入后整段回读，任一站点既非 stock 也非目标则整次拒绝（`OG: HS table guard`）；库未映射报 `OG: HS no mpr`，读写失败报 `OG: HS table io`。接入点：`apply_impl` 在 `candidate_select(1)` 成功后对 format 6 且非 5.7K 应用，失败则 `candidate_select(0)`+guard 回滚并返回错误码；关闭 OG 的两条路径调用 `ramfx_hs_geom_restore()`。同时删除 `-77`（HS 阻断）与 `mode_block` slot 1 的 HS 拦截。**av-cam 的 29 descriptor + 70 profile 未改**，若 HEVC 仍拒开，需再做该层。包 module `94e9ba57988ddbdc7ea99a92b0c5915771af307feea300c3ec618ef24da56994`（129584B，分片 61440/61440/6704），trigger `8b25e702929f32f06934994b67011decfe616a8c5b467d748d4afa773e534de8`。
- 七追加（HS 实验结论：失败，功能不开放）：真机导入后 HS + 4K OG 仍然重启，说明 libmpr comb/MP4 轨高不是充分条件（av-cam descriptor/profile 或更深层仍是阻断点）。按用户决定**不开放 HS + 4K OG**：删除 `hs-geom.c` 及其全部接线，恢复 `-77`（`OG: HS unsupported`）与 `mode_block` slot 1 拦截。回退后 module 与删除 High ISO NR 时逐字节一致：`12ef6dd43bb04127e426cf3501433a3c002f6cb62b1906aabbacd88f4bcee67b`（129536B），trigger `4ef7a02d7544bd14ffc940833bda3ba8ff2f66daeb5460e45533c2fcd2aacd3f`。5.7K OG 仍依赖 HS，不受影响。
- 八追加（S / 5.7K 重启回归定位）：git 历史显示唯一改动 OG **写入策略**的提交是 `b4e1775`（“treat S16 guards as advisory and allow every codec”）。它把 S16/Site guard 从硬门控改为“站点字节一致时绕过”，于是编码/录制状态变化导致 guard 不符时仍会写入非预期页面；在此之前（`64924f63` / 10:54 包 `e578d695`）任何 guard 不符都是 `guard mismatch; nothing written`，这也是 S/S-I/5.7K 当时稳定的直接原因。处理：恢复 `og4-live.c` 的硬 guard（保留站点一致性统计供后续判断），其余提交（agent 编码限制、HD OS、删 NR、HS 阻断）保持不变。包 module `d7b315b167e8602e824da4346e9e1de36cc3f3cc1a44c46da2ce454dd5196806`（129536B，分片 61440/61440/6656），trigger `3ab9ad73c8fa9f8285f61bec0719f19bc7b3dcc18ee8e3980d11933458d3ec57`；产物中 `guard overridden` 计数为 0。
- 九追加（对齐 pilot 已验证规格）：按 pilot `FX30-OG-HANDOFF.md` Tier 1 的相机验证边界收紧本机门控——4K OG 只允许 XAVC S 4K（format 7）且 NTSC 23.98p（rate 4）/ PAL 25p（rate 3）/ PAL 50p（rate 1，仅 4K）；NTSC 30p 从 `ramfx_og_rate_ok` 删除（pilot 明确“encoder 未配置，禁止录制”）；HS 4K 仍 `-77` 阻断；HD OS 恢复 `XAVC S HD`（format 8）要求。菜单提示：4K OG `OG: use XAVC S 4K`、HD OS `Use XAVC-S-HD`。数据层无需改动——`gen-og4-data.py`（历史提交 `272dd54^`）本身就由 `ogsq_fx30_v2` + `ogfile2560_hs_s_fx30_v2` + `ogfile50p_fx30_v1` 生成，传感器 9 站点 + 5 条 drive record + 编码器 2560 行（含 MP4 轨高与 libmpr comb）均已在内。包 module `a3a03cfd17db30ae7bbc4038a8ded6d088824aa7ef970d54b2f5ec804adf0ccf`（125440B），trigger `84d808d4154f86d090878ef0c12b87bb401bd31da8d7c94f33644eccfd0cdb16`。
- 十追加：按用户要求重新放行 NTSC 29.97p（rate 2），`ramfx_og_rate_ok` 恢复 `region==0 → rate 4 或 2`；质量档沿用 25p/30p 表 `{22,18,14}`。pilot 未验证 30p 的编码器路径，故该帧率输出仍视为未验证，录制结果需自行确认。包 module `40a543763b403e59a324f8caed1162bce6194535a1cccfff70fdf4ebfda7c441`（125440B），trigger `282d34c403bd9175b750d56452ba3f902a97048437be7a7ebe57f516b0d07230`。
- 十一追加（NTSC 30p 反馈：只显示 `Check Settings`）：根因是提示归一化——`-81` 的原文 `RECOVERY: Stock in Still` 含 3 个空格，被 `record_notice` 改成 `Check Settings`；豁免条件原为 `"OG "` 前缀，`OG:` 不匹配。处理：豁免改为 `"OG"` 前缀；`-81` 改为 `OG: stock recovery`；`-75` 改为 `OG: 4K 100/150/200M`（4K 原生码率要求，pilot 表：HS 200/150/100M 420、S 200/150/100M 422、S-I 全帧内）。30p 仍走 format 7 的质量表校验 `{22,18,14}`。若 30p 点击后显示 `OG: stock recovery`，说明 CP 站点在 30p 下的字节与表不符（pilot 明确 30p 编码器未配置），需要新抓取的 30p 站点数据才能支持，不能靠放开开关解决。包 module `05f9318ba8802a832d5298a04869aea266eddb1935ef34e3634cfe9ac7700338`（125440B），trigger `62eca332592dc82540aa5fec587589e6d8a6af11fe59fc996e97185ca905f2f9`。
- 十二追加（按用户选择“HS 全部帧率放行”）：删除 `-77`（`OG: HS unsupported`），`quality_spec` 对 format 6 直接返回 0（HS 质量枚举未抓到，`count=0` 不做质量校验）；`mode_block` slot 1 允许 format 7 与 6（其它编码提示 `OG: use XAVC S/HS 4K`）。HS 4K 现在在 NTSC 23.98/29.97p、PAL 25/50p 全部可选，**已知风险**：HS 4:2:2 10-bit 在 4K OG 下可能录制即重启（pilot 与本机均出现过），重启后补丁全丢需重新导入；参考设计 `ogfile2560_hs_s_fx30_v2` 只覆盖 23.98/25p 的编码器行。包 module `77b896dde53e16f053660d5c67d3b4a46aa1a7f374b3e03c55b8b44b125a8b9f`（125440B），trigger `2f80899253943dffe815734e93c80027d2faaea01964b49b545eb37ba32f484a`。
- 十三追加（HS 422 200M/150M 提示需要 XAVC S）：把 slot 1 的编码门控改为“分辨率类别”判定——允许 format 6（HS 4K）、7（S 4K）、10（S-I 4K），拒绝 HD 编码；被拒时把实际 format id 显示出来（`OG: fmt <id> not 4K`），用于区分“编码读错”与“旧模块未更新”。包 module `6a6b14c7503574fa65bb2765adb5ac26570a47a7d54c39b243e188c49ff887ba`（129536B），trigger `e24922e998a21b55c81447d99ac2c3d9bad176c41313e7278b814b018fea3fae`。
- 保留：4K OG 主记录补丁、5.7K OG、High ISO NR。Proxy 几何结论不变：1920×1080 条目与 HD 主记录共用，无 Proxy 专用静态 site。

### 2026-12-24：4K OG + XAVC HS 码率自动归一到 4:2:0 10-bit（构建通过，未真机验证）

- 需求（用户）：HS 下先调好码率，再开 4K OG 时自动把码率调到 4:2:0 10-bit 档（HS 50p 的 200/150/100/75/45 五档里的 4:2:0 项）。
- 依据：`reference/fx30-senser-map-main/docs/23-FX30-6.01-HS-4-2-0-10bit-50p-open-gate-2026-11-30.md`（6.01 HS 4:2:0 10-bit 50p OG 25 条成片，45M/150M 两族）与 `research-log/48-50p-试验过程日志-2026-12-02.md`（HS 4:2:2 10-bit 50p 在 2560 下开录即重启，100M/200M 双档）。原生 HS 表把同一名义码率拆成 4:2:2 与 4:2:0 两行：23.98p 的 100M/50M 有 4:2:0 兄弟（16→17、23→24），50p 的 200M/100M 只有 4:2:2（8→12=150M、16→21=75M），150/75/45 本身就是 4:2:0。
- 实现：`quality.c` 新增 `ramfx_hs_quality_420(base)`——format 6 且 rate=4/1 时先 `anchors_match` 校验 stock 表结构，再按映射写目标档并回读；目标行 inhibit 被置位报 `OG: HS 420 locked`，回读不符则写回原值并报 `OG: HS 420 rejected`，当前码率不在映射内报 `OG: HS select bitrate`。`og4-profile.c` 的 `apply_impl` 在 `ramfx_og57_select` 之后、`profile()` 之前调用（只针对 4K OG，5.7K 保留原生 HS 路径）；`quality_spec` 对 HS 4K 返回 4:2:0 档位表（`{17,24,27}` / `{12,21,26}`），`profile()` 因此对 HS 4K 也做质量校验，`-76`（HS 帧率不是 23.98/50p）与 `-78`（未落到 4:2:0）在 `og.c` 映射为 `OG: HS 23.98/50p`、`OG: HS needs 420M`，详细原因经 `ramfx_og_hs_issue()` 透传。
- 包（prebuilt/fx30-6.01）：module `d513a533172deb4db911ebbce705f1e0a3c0ba359c29056f7455957e46c81be7`（125440B，分片 61440/61440/2560），trigger `119283956b80a676918a5c1bf0c58d8c26721f9cc66259484dd6e6011eaaf5c9`（11800B）；manifest/重组/trigger 绑定校验与 `fx30.py load-ramfx-chunked --dry-run` 通过。
- 未验证/风险：真机未跑；HS 4K 23.98p 的 4:2:0 在 2560 高度没有成片证据（社区成片是 HS 4:2:2 23.98p）；关掉 OG 不会自动恢复原 4:2:2 码率（只在开 OG 时单向归一）；OG 激活后若从原生菜单改回 4:2:2，本补丁不做运行期拦截，仍可能重启。
- 说明：与 HEAD 相比 module 从 129536B 变为 125440B 是 `-flto` 内联差异（同源 HEAD 重编可逐字节复现 `6a6b14c7…`/129536B），不是功能删减。

### 2026-12-24：OG 激活期原生 HS 菜单 4:2:2 行禁用 + HS24 setter 拦截（构建通过，未真机验证）

- 需求（用户）：原厂的 4:2:2 10-bit 菜单仍然会影响——上一版只在开 OG 时单向归一码率，OG 激活后用户仍可从原生菜单选回 4:2:2（23.98p 完全没有拦截，50p 虽已有 setter 拦截但菜单行照常可选，拒绝写入会造成 UI 状态不一致）。
- 实现（`og4-native-guard.c`，全部走 guard 既有 `/proc/self/mem` 写通道，pre-image 不符即整体拒绝、OG 不开）：
  1. **HS24 质量 setter 拦截**（新增第五个 parent hook：parent `0x43ece98` pid `0x3a5`）——armed 期间只允许 17/24/27（100M/50M/30M 4:2:0），其余静默拒绝并记 `FX30_RAMFX_OG_GUARD reject HS24 quality=<v>`；与既有 HS50 hook（12/21/26）同级。
  2. **四行 4:2:2 菜单行 inhibit 覆盖**——把 HS24 100M/50M（rows `0x43edb40` slot0/2）与 HS50 200M/100M（rows `0x43f7468` slot0/2）的行 `+0x78` 可用性回调改写为模块内 `inhibit_always()`（恒返 1）。依据 `qemu/.../native-burst-menu-binary.md` 的结论：`+0x78` 是原生菜单 ENTER 前的逐值 inhibition 读取，非零即拒绝选择。关 OG 时随 guard 一并恢复。
- 锚点静态核验（stock appFw.so 字节级，全部命中）：HS24 父结构 +0x64=0x3a5/+0x78=0x1de76b4/+0x80=0x1e4a654/+0xa8=0x1e2e718/+0x58=0x43edb40；四行 +0x40 value、+0x44 pid、+0x78 原回调（0x1e2e868/0x1e2e7f8/0x1e2e9f0/0x1e2e980）、+0x22=1 全部与 pre-image 一致。
- 构建（WSL `/root/ramfx-build/hs420lock`，-Werror + GLIBC≤2.17 校验通过）：module `5334b7f7823a213dc5c2b0e6757c89ec72f46548a71b31ac917150af58bc3d44`（129792B，分片 61440/61440/6912），trigger `70a6ae10f67734fa03c667d1b8fcce64cd02d3a0e40bf5e3cf2cf5656afec47d`（11800B）；manifest/重组/trigger 绑定与离线 dry-run（simulated loads 1、残留 0）通过；`HS24 quality`、`row preimage failed` 字符串已确认在产物内。产物已同步 `ramfx/prebuilt/fx30-6.01`。
- 未验证/风险：行 inhibit 非零在原生列表中的确切表现（灰显不可选还是 ENTER 拒绝）未在 QEMU/真机确认——两者都能阻止选中，但视觉表现以实测为准；5.7K OG 共用同一 guard，HS 422 行在 5.7K 激活期同样禁用（2560 高度 422 重启风险相同，行为一致属预期）；关 OG 全部恢复，不留痕迹。

### 2026-12-24：200M 4:2:0（value 9）归一化 + guard 同值重写放行 + 5.7K 感知（构建通过，未真机验证）

- **200M 4:2:0 10bit 实锤存在**：stock appFw 质量值枚举中 value 9 = 200M 4:2:0 10bit——小表 0x3a2/0x3a3/0x3a6（各两行 {2/4,9}+哨兵30）即 100p/120p 质量表，对应 S&Q 枚举 `XAVC_HS_4K_120P_100P_200M_420_10BIT`/`280M_422`；50p/60p 全家扫描确认原生无 200M 420 行（`50P+200M_420` 零命中）。另核实 XAVC HS 4K 原生速率 {0,1,4,5,6,8}，**无 25p/29.97p**（hevc30 项目就是为此而生）；5.7K OG 25p 标准配方只能是 PAL XAVC S 4K 25p。
- **归一化映射（用户决定）**：hs50 映射 8→9（200M 422 直升 200M 420，不再降 150M）。value 9 在 50p 表无原生行，跳过行/inhibit 检查直接写+回读；被拒则回退 150M（stderr 记 `value9 refused`/`fallback`）再失败回滚原值报 `OG: HS 420 rejected`。`qualityhs50` 与 hs50og 菜单表同步加入 9（RAMFX Quality 页出现 `200M 4:2:0 10bit` 首行），guard 白名单同步放行 9。
- **guard 修正一（同值重写放行）**：四个 setter hook（HS4K/S4K rate、HS50/HS24 quality）全部改为先放行同值重写——`hook_format_set` 原作者显然知道模式切换会经 setter 重写活动设置，rate/quality hook 不做同值放行就会丢写 → decl/current 脱同步。
- **guard 修正二（61cc147 遗留硬编码）**：`hook_hs4k_rate_set` 的 `value!=1`（只许 50p）与 `ramfx_og_rate_ok`（NTSC 4/2、PAL 3/1）直接矛盾，对 23.98p 是致命的；改为镜像 `rate_allowed()`。
- **guard 修正三（5.7K 感知）**：5.7K 设计是「原生 HS 质量路径」（23.98p 422 在 2560 有社区成片），og57 时 HS24/HS50 质量 hook 全透传、四行 inhibit 覆盖不应用；4K OG 行为不变。
- **5.7K OG 25p 录制时重启分析结论**：未提交工作树对 PAL XAVC S 4K 25p 标准路径是惰性的（归一化只跑 HS/非57、quality_spec format7 分支未改、HS hook 全是休眠参数、og4-live.c 注入数据 HEAD 与工作树逐字节相同）——重启不是这两版改的；写入路径是全有或全无硬 guard（`nothing written` 中止），可排除半补丁。嫌疑在已提交历史（826c2fd NTSC 表大改、5.7K 编码路径本身从未上游验证过——pilot Tier 2 明确 NOT RUN ON ANY FX30，ramfx 线 C0580 成片后的回归点未定）。
- 包（prebuilt/fx30-6.01）：module `5427a02baac25fd860a535e026d06849bb84613cdbc2103c1d43ba49998dcd64`（129792B，分片 61440/61440/6912），trigger `fc8d51639332141975081ff02cb3cf7ac8ac277a9e652c6b84fe7cc993268067`（11800B）；manifest/重组/绑定/dry-run 通过。
- 未验证/风险：value 9 在 50p 上下文从未有任何机身跑过——setter 是否接受、编码器是否按 120p 参数错配、成片是否有效全部未知，首次开 OG 观察 stderr 的 fallback 标记；原生菜单 50p 列表没有 value 9 的行，选中后原厂菜单可能显示空白/异常（外观问题）；5.7K 重启根因未定位，本包不含针对性修复。

### 2026-12-25：5.7K 录制重启根因定位与修复（待真机验证）

- **根因**：`55a10a5`（12-22，4K-only playback）给 encoder() 加 `limit=og57_sel?sel_lm():sel_end()`，意图只跳过 5.7K 回放行；但 gen-og57-data.py 把录制关键的 `g_videoParamComb` 输入分辨率行（L1-comb×4）、L3-elst、L4-mp4size writer 行与回放行混在同一 LM 区段，一刀切把它们全砍了。没有 comb 行，libmpr 侧编码器输入仍是 3840×2160，开录时与 CP 输出的 5760×3840 错配 → 录制键按下瞬间重启。12-14 `65c54c9` 初版是全量应用（`p<raw+sel_end()`）且真机验证过首条 5760×3840 25p 290Mbps 成片，此后 5.7K 再未工作。
- **pilot/upstream 对照结论**（A6700 video_modes）：切模式时一次性写全 av-cam 描述符+libmpr comb/writer+CP 表并显式 seq 0xCA 重建管线；录制路径零介入（rec_guard2/pb_guard 仅切换窗口）。ramfx 4K 的 av-cam 行已验证是 hs_s 设计完全超集（132/132 含 HEVC 29desc+70profile），HS+4K OG 重启是 upstream 也未解决的独立问题，与本次修复无关；value 9 系 120p 描述符键值，50p 引用可能错配，实验线放弃。
- **修复**：encoder() 恢复 65c54c9 全量行为（删除 57 特判 limit）。5.7K 回放行随之恢复（回放仍是实验性，与录制无关）。
- 包（prebuilt/fx30-6.01）：module `5602dec024f14daf0096753694e7d9ff2b8e566a90495be3077f8c251a7752b3`（129792B，分片 61440/61440/6912），trigger `c113623171f3f5b49c6525d4245926c1f1ac857d3b6d8c8de5ed3ba6ce374dd5`（11800B）；manifest/重组/绑定/dry-run 通过。未真机验证。

### 2026-12-25 追加：5.7K NTSC 29.97p 禁止 + value 9 撤除

- 真机确认 NTSC 29.97p（rate 2）5.7K OG 重启——无 OG 编码器描述符（设计仅 23.98p/25p），符合预期。`ramfx_og_rate_ok` 收紧：5.7K NTSC 仅 rate 4、PAL 仅 rate 3；4K OG 的 29.97p 保留 user-enabled 未验证状态。
- value 9（200M 4:2:0）实验失败撤除：setter 接受但录制时重启（120p 描述符键值在 50p 错配）。hs50 归一化回退 8→12（200M 422→150M 420），hs50og 菜单/qualityhs50/guard 白名单同步撤 9。
- 包（prebuilt/fx30-6.01）：module `f08dc4f111537cf372c82660992a8f31f6af0329cabd748bb0eceda2bfaec668`（129792B），trigger `abe20ed1226027eb542109a3ca6b7f9fbe4d95ce8e3fcd10c2553d35c9e7243e`；dry-run 通过。
- HS 25p/29.97p 解锁实现配方已存 [hevc30-port-recipe.md](hevc30-port-recipe.md)，待新会话启动实现。

### 2026-12-25 追加二：200M 420 路线拍板——描述符改装（待实现）

- 用户决定走描述符改装路线，donor=原生 200M 422。机制与字段位置已并入 [hevc30-port-recipe.md](hevc30-port-recipe.md) 第 10 节。value9 路线已证死路（setter 接受、录时重启）并撤除。

## 2026-12-24 200M 4:2:0 描述符改装 v1（未真机验证）

**包**: module `526b9325f2eeaeb22a26c9afca56cf003aae260cd5f3e04b2954700954f5d52b` (129792B),
trigger `fe3a3aa1a056316cabe2cc3bd8f616e3c626ac2aa53b6ef53106f28372cc4c4e`。dry-run 11/11 PASS。

**机制**（上游 hs50_bitrate.h 的 FX30 移植，用户拍板"用 200M 422 改装"）：
牺牲 HS 50p/59.94p 的 45M 4:2:0 档（菜单 value 26），把其三份编码器 profile 的
率控参数（+0xac..+0xc3 共 24B：target/max/CPB 三对 scale+value-1）改写为原生
200M 4:2:2 (class 21) 同帧率 profile 的参数。donor 与目标同帧率，HEVC 率控与色度无关。

**FX30 av-cam profile 表结构**（本次逆出，av-cam.bin sha256 35a17d2b…）：
- profile 结构体 stride 0x100，key u32 在 +0x20，率控 24B 在 +0xac，level u16 在 +0x86 附近
- 文件偏移==内存偏移（AVBASE+0x390000 窗口内，与 og4-live.c encoder 行同一模型）
- 50p(rate1)/59.94p(rate0) HEVC 4K 档位→class→码率→chroma 完整映射：
  class21=200M/422(v8) key 101514/101515/101520/101521; class23=150M/420(v12) key 1018xx/1021xx;
  class26=97M/422(v16); class31=75M/420(v21); class33=57M/422(隐藏); class35=45M/420(v26)
- 改装目标 key/base：rate0: 102106@0x3c84e8, 101818@0x3c86e8, 101820@0x3c88e8;
  rate1: 102107@0x3c85e8, 101819@0x3c87e8, 101821@0x3c89e8（六份全验 stock 字节一致）
- donor 24B: `08000000ae2f000008000000a230000006000000310a0300` (200M/204M/204M)
- stock 24B: `0000000094ba0a0006000000c52d0000040000006bdc0200` (45M/48M/48M)

**实现**: `ramfx/modules/capture/hs200m.c` — constructor 自举一次性补丁，三重守卫
（key 校验+stock 字节校验+回读校验），幂等，任何不符即跳过该 profile。stderr 记
`FX30_RAMFX_HS200M patched=x already=y skipped=z`。build-camera.sh 通配自动收编。

**v1 已知限制**：
1. libmpr 显示常数未补丁——菜单仍显示 "45M"，实际录 200M（GetVideoBitrate/writer/
   MovieRemain 三处 FX30 偏移待逆；上游 A6700 有对应机制 hs50_bitrate apply 层）
2. 200M@50p ≈ 25MB/s 持续写入，V60/V90 卡必备；编码器负载/发热无先人数据
3. 只覆盖 50p/59.94p；23.98p 的梯子不同（100/50/30M）未动
4. 编码器是否真吃改装参数只能真机试——若录出文件码率 ~200Mbps 即成

**真机验证方法**：导入后进 HS 50p（PAL）或 59.94p（NTSC），画质选 45M 4:2:0，
录 10 秒，电脑上查文件码率。~45Mbps=未生效（查 stderr 日志），~200Mbps=成功，
重启=编码器拒绝改装参数（拔电池恢复，上报）。

## 2026-12-24 200M 422→420 色度转换 v2（替代 45M 改装方案，未真机验证）

**包**: module `b7a7f1acc21982244e18971572ed58d292555ea1ab2f948a8d371e48761bf3de` (133888B),
trigger `2e9738ecdd7c534fe66d6a7fd1b6b4a1fce721c9bee6f46a18c470160f1449d6`。dry-run 11/11 PASS。

**用户拍板路线变更**：不牺牲 45M 档，直接把原生 200M 4:2:2 档（菜单 value 8）转成 4:2:0。
码率不变 → 菜单标签/GetVideoBitrate/剩余时间全链路天生正确，零 libmpr 工作。

**色度转换映射**（同 class 420/422 对字节 diff 逆出，key102000-vs-101702 class26 + rate3 对交叉验证）：
- 描述符（stride 0x90）：+0x14 1→0，+0x83 2→1（其余差异仅 key 本身）
- profile（stride 0x100）：+0x18 1→0，+0x8f 2→1，+0x9d 4→2，+0xa0 2→1（率控字段不动）

**目标**（class21=200M 四 key，desc/prof 基址全验 stock）：
101514(d0x3a2088/p0x3c66e8) 101515(d0x3a2118/p0x3c67e8) 101520(d0x3a2478/p0x3c6de8) 101521(d0x3a2508/p0x3c6ee8)
rate0=59.94p(101514/101520) rate1=50p(101515/101521)，各两 key（用途未细分，全转）。

**实现**：hs200m.c 重写——每 key 描述符 2 字节 + profile 4 字节，守卫同前（key 校验+
stock 字节校验+幂等），日志 `FX30_RAMFX_HS200M 420conv patched=x already=y skipped=z`。
45M 档恢复原厂（v1 retune 已撤）。

**风险/未知数**：编码器输入管线的色度格式是否随描述符端到端协商——若管线按 422 喂帧而
编码器配 420 输入，开录可能重启（拔电池恢复）。这是本版的核心实验点。

**真机验证**：HS 50p/59.94p 选 **200M** 档录 10 秒 → 电脑查文件：HEVC 码流 chroma_format_idc
（MediaInfo 显示 4:2:0 vs 4:2:2）+ 画面是否正常。4:2:0 且画面正常=成功；绿屏/花屏=色度
平面错配（上报）；重启=管线拒绝（上报）。

## 2026-12-24 文件合并 + 用户需求登记

- hs200m.c 并入 quality.c（369 行），删除独立文件。产物哈希不变 `b7a7f1ac…`（同一二进制）。
- **用户文件纪律：尽可能不新增文件，可合并则合并，但单文件不宜过长。**
- **用户新需求（待设计实现）：OG/OS 激活期间严格限制原厂菜单可选的码率与帧率**——
  即扩展 native-guard：不只拦 setter/隐藏 422 行，而是把 OG/OS 不支持的码率行/帧率行
  全部做行级 inhibit（参考现有四行 422 的 +0x78 回调改写机制），让用户在原厂菜单里
  根本选不到无效组合，而不是选了再拦。涉及帧率行（需定位速率表行的 inhibit 回调位）
  和 5.7K/4K OG/HD OS 各自的码率白名单。排期在 hevc30 解锁之后或合并设计。

## 2026-12-24 OG 帧率行级限制 + 29.97p 关门（未真机验证）

**包**: module `2bc952ada42f9f72f7b16d3ba586442b658eb352d5486063a217ac1ad26ddc1b` (133888B),
trigger `91e97019f28358bc8c5a0080812d8b0d3279f0e670dee99115933f44a7556e7b`。dry-run 11/11 PASS。
含此前全部内容（200M 422→420 转换、5.7K libmpr 修复、guard 修正）。

**用户需求落地：OG/OS 激活期原厂菜单行级限制**：
1. **29.97p 全关门**（video-rates.h）：XAVC S 4K OG 29.97p 真机确认开录重启（无 OG 描述符），
   `ramfx_og_rate_ok` NTSC 只剩 rate 4（23.98p）。两档 OG 严格 23.98/25p，PAL 50p 仅 4K。
2. **帧率行级 inhibit**（og4-native-guard.c 新增）：arm 时遍历 HS/S 两张原生速率表
   （HS 父 0x43dd5a8 rows 0x43df420×6、S 父 0x43d7398 rows 0x43db120×8，stride 0x98），
   逐行校验 value(+0x40)/pid(+0x44)/原回调(+0x78) preimage（已离线逐字节核验 ALL-MATCH），
   不在 `ramfx_og_rate_ok` 白名单的行 +0x78 改写为 inhibit_always——**原厂菜单直接灰掉选不到**。
   白名单与 setter hook 完全同源；格式差异从行存在性自然得出（HS 表本无 25p/29.97p 行）。
   disarm 全恢复。preimage 任何不符 → guard 整体拒绝 → OG 不开（fail-safe）。
   行结构：HS 值{0,1,4,5,6,8} S 值{0,1,2,3,4,5,6,8}，禁用 5/6/8 高速档无害（S&Q 本就须退出）。
3. 码率侧此前已齐（HS 422 四行 inhibit）；XAVC S 沿用原厂表无需限制；HD OS 全帧率合法无需限制。

**真机验证点**：开 4K OG 后看帧率菜单——NTSC 应只剩 23.98p 可选（29.97/59.94 灰）、
PAL 剩 25p+50p（XAVC S）或 25p（HS 表无 25p 行，实际只剩 50p 可选+23.98——按表自然得出）。
5.7K：NTSC 只 23.98、PAL 只 25。

## 2026-12-24 200M 兼容链路打通（用户决定：200M 行保留+自动 420，试不行再关）

**包**: module `60ff4236ffff0b893048c215cd31f634ef6721661314410d65365263abf2b00f` (133840B),
trigger `d8735c9ee83b2130cc06ed7f1a5effffd27f2a5bc9f416515b31881e44b5a382`。dry-run 11/11。

用户用 CF-A 卡（卡速非问题），原厂 200M 4:2:2 可选——之前灰行是 OG guard 自己藏的。
决定：200M 档全链路保留，配合 hs200m 转换即"选 200M = 录 200M 4:2:0 10bit"。

**四处兼容改动**：
1. og4-profile.c `qualityhs50`={8,12,21,26}（count 4）——OG 激活校验不再拒绝 value 8
2. quality.c hs50og RAMFX 菜单加回首行 `200M 4:2:0 10bit`（slot0 value8，顺序与 values 对齐）
3. quality.c hs50_420 归一化 {8,12}→{8,8}——200M 不再降档 150M；100M 422 仍降 75M
4. og4-native-guard.c 删除 HS50 200M 行 inhibit（行在 OG 期恢复可选）+
   hs50_quality_allowed 加 value 8

**仍是实验**：hs200m 转换本身未真机验证——若录出仍 422/花屏/重启，用户会回报，届时
回退路径=恢复降档+重新隐藏。100M 4:2:2（value 16）仍是真 422，行依然隐藏、setter 依然拦。

## 2026-12-24 OG+Proxy 1920×1280 取证计划（修正版：CP 不可模拟，全程真机）

前文（"OG + Proxy 1920×1280（3:2）几何调查"节）提出的"QEMU 内开 OG+Proxy 读 CP 实参"
**不成立**：QEMU 无 CP CPU 模型，cpapp-b.bin 仅作为静态数据加载在 `0x108000`，CP 代码
从不执行——`0x1a46e8` 的消息构造、`0x46c7d6` 的分支选择、`0x4644bc` 的 size table 运行期
写入在 QEMU 里一概不发生；size table（`0x155d3bc`）在镜像文件范围之外，QEMU 中从未被填充。
AP 侧 av-cam/libmpr 代码虽执行，但录制管线建构依赖 AP↔CP 握手，CP 不应答则走不到 proxy
配置路径。结论：**proxy 几何链取证没有任何环节能在 QEMU 做**；QEMU 只剩 patch 写入机械
（guard/rollback 对静态镜像字节）与菜单强制逻辑的验证价值。

修正后的四阶段计划：

**阶段 0（离线静态，零成本，先行）**：枚举 av-cam.bin（sha256 `35a17d2b…`）proxy
profile/descriptor 表——proxy 编码使用哪些 profile key、表内是否存在任何 3:2 /
1920×1280 proxy 行。分支决策：存在 → key 重定向路线；不存在 → donor 描述符改装路线
（参照 200M 4:2:0）。已有基础：HS200M 逆出的 profile 表结构（stride 0x100、key @+0x20、
文件偏移==内存偏移）。

**阶段 1（真机，CP 内存快照 diff）**：stock+proxy 录制中 vs OG+proxy 录制中，用
`sen_dma_transfer` 读方向（kit/ADC14 USB 服务会话已验证）或 pilot `cp_mem`（UIPC v4）
抓取同一组 CP 区域快照（size table `0x155d3bc` 周边、proxy 消息缓冲区、`[r8+0x5a0]`
栅格请求结构）做 diff。产出：proxy 独有的 1920×1080 携带点清单（区别于 HD 主记录共用项）。

**阶段 2（真机，AP 侧进程内取证）**：libmpr `GetProxyProfile` 返回的 profile key、
`SetProxyReadyParam` 拷入 RecAttribute/BufferAreaInfo 的几何字段实值。机制：模块本就在
im.elf 进程内，`/proc/self/mem` 写通道与既有 libmpr 补丁同路径，可加日志 hook 或运行时
直读 profile 配置对象 `+0x784/+0x86c/+0x870/+0x874/+0x868` 字段。

**阶段 3（合并定位 → 补丁设计 → 验证）**：三段数据合并确定 1920×1080 从哪一环注入，
再定补丁落点；补丁遵守 verify-write-verify-rollback 纪律；QEMU 仅验证写入机械，
出片必须真机（MP4 头为准，不信 XML sidecar）。

纪律：未取证前不写任何猜测性补丁（2026-12-24 entry11/13 实验已证伪猜测路线：patch
可写通但 proxy 编码器不读那些条目）。

## 2026-12-24 5.7K 机内回放结案（用户决定：禁用，不再做兼容）

**问题**：5.7K PB 做不到吗？参考 pilot——他们也做不到，则禁用 5.7K PB 不再兼容。

**pilot/上游 verdict（均确认做不到）**：
- pilot 根本不开放 5.7K（Tier 2，从未在任何相机运行）；其回放修复 pilot_playback.c 是
  4K 专用的 avdec8k 衍生（仅 3840×2560）。
- 上游 PORT_NOTES 把 5.7K playback 列入 Not-known；avdec8k 即便对 4K 也"Not run on any
  camera"。avdec8k 机制本身是把解码通道重定向到 7690×4320 行（尺寸上装得下 5760×3840），
  但硬件解码缓冲分配与退出路径从未被证明，真机反馈为进预览后定格。

**当前构建盘点：5.7K PB 无可再删**——解码侧配对本就未对 5.7K 启用：
`playback_compatible()` 在 og57 选中时拒绝（"Check OG Mode"），`prepare_pair` 对 is57
直接返回 NULL 跳过 `set_og_playback(1)`，菜单项就是"5.7K OG"无 PB 字样。

**为什么"禁用后点视频跳出无法播放"做不到（结构性，非配置问题）**：
1. 离线 Unicorn 实证（playback601.py）：只有 og57 修饰后的 libmpr 让 5760×3840 通过
   Validator；stock libmpr 不过校验。即校验通过是 og57 补丁的副作用。
2. og57 libmpr 全部 14 行均为录制关键行：L1-comb×4（g_videoParamComb 编码器请求栅格）、
   L3-elst×1（录制编辑列表）、L4-mp4size×9（MP4 writer track/stsd/PROF 尺寸，全为 code
   行）。**不存在只服务回放的行**，删任何一行即破坏录制（55a10a5 已证：砍 LM 区段后
   开录瞬间重启）。
3. 因此"OG 激活期点视频干净拒绝"无法靠删除实现；唯一路径是新增反向补丁（拦截校验或
   让解码通道快速失败）——研究级工作、有殃及原厂回放的风险，与"不再做兼容"矛盾，不做。

**实际行为分两半**：Standard/stock 模式下 5760×3840 不过校验 → 干净拒绝（用户期望的
"无法播放"本来就在那里）；5.7K OG 激活期点开片段 → **死机**（2026-12-24 用户真机实证
纠正：不是"定格后机身仍有响应"，是真死机，只能拔电池）。代价：拔电池 = ramfx 全丢 =
拍摄中途须重新部署。操作纪律已写入 og-os-support-matrix.md §3.3。
另已证"5.7K 不走 4K PB"（三层证据见 matrix §3.3）：定格现场是纯原厂解码器。

**未检证实的残余未知**：avdec8k 解码补丁从未在 5.7K 下真正应用过（候选版仅解除前置
冲突、"没有分配新的硬件解码缓冲"）——按用户决定此研究线关闭，不再追求。

### 后续更正（同日，用户要求封死回放）：校验放行行已剔除

上文"无法靠删除实现干净拒绝"的结论**被静态分析推翻并修正**：
libmpr validator `0x222268` 是纯立即数级联比较（不读表），其"7680×4320 合法"比较由
两条指令构建。上游 ogfile57 设计 14 行均不在 validator 内；ramfx packed57 blob 中
**多出 2 行项目自加补丁**：`0x22235c`（宽 7680→5760）与 `0x222360`（高 4320→3840），
正是把校验偷换成放行 5760×3840 的全部原因——纯回放兼容行，录制不依赖
（上游录制设计本就不含它们；`0x22234c`/`0x22236c` 两处为 change=0 guard 行不改写内存）。
**已实施**：解包 packed57 → 剔除该 2 行 → 重打包（literal-only，END57 20854→20826，
行数 405→403，LM57 边界不变）写回 `og57-data.h` 并脚本自验（重解包/重解析/行数对齐）。
待真机验证：① 5.7K OG 录制仍正常（排除 validator 也在录制管线路径的尾险）；
② og57 下点 5.7K 片段 → 干净报无法播放；③ 4K OG+PB 回放不受影响。
⚠ og57-data.h 生成器 gen-og57-data.py 不在仓库——本次为 blob 直接手术，
若日后重新生成 blob 须重新剔除这 2 行。

## 200M 4:2:0 转换——OG 交互核验与诊断强化包（2026-12-22 续）

**用户真机回执：选 200M 4:2:2 10bit 开录重启（模式未指明，推定 OG）。** 离线核验结论：

1. **ogfile50p 设计不冲掉转换**：482 个写入站点逐字节核对——设计对 class-21 key
   （101515/101521）只写几何（desc +0x78/+0x80 高度 2160→2560；profile +0x06/+0x38/+0x8c
   几何、+0x56、+0x9e level 5.1→6.0），与转换字节（desc+0x14/+0x83、prof+0x18/+0x8f/+0x9d/+0xa0）
   **零重叠**；guard 行同样零重叠——OG 激活既不拦也不冲。
2. **覆盖一致性**：200M 档拿到的 OG 写入模式与已验证出片的 45M 档**逐点相同**（+0x06/+0x38/+0x56/+0x8c/+0x9e）——几何不缺。
3. **码率免责**：100M 422 OG 重启而 150M 420 OG 出片——决定变量是色度不是码率。
4. **采集管线能力证据**（doc23/research-log48）：AVC 4:2:2 50p@2560 有成片——CP 能喂 422@2560@50，
   HEVC 422 重启的 choke 在编码器内部，理论上 420 转换正好绕开。
5. 结论：纸面链路自洽，重启只剩两解——(A) 帧格式错配致命（菜单值 8 把管线配成 422、
   编码器按 420 期望，平面布局打架）；(B) 补丁未生效（constructor 时机/跳过）。
   **判决实验：Standard 模式不开 OG 录 200M**——原厂 Standard 200M 是出厂功能绝不自重启，
   重启即证 A 死刑；录出 420 即成功；录出 422 即补丁未生效。

**本包诊断强化三件套**（quality.c / og4-profile.c）：
- `hs200m_probe()` + RAMFX Quality 菜单 200M 行**动态标签**：转换在位显示
  `200M 4:2:0 10bit`，未生效显示 `200M 4:2:2 10bit (stock)`——补丁状态机上可见，
  不再只能靠 MediaInfo 事后猜。
- `ramfx_quality_apply()` 入口重应用转换（幂等）。
- OG 激活路径 `ramfx_og57_select` 成功后重应用转换（字节不相交，顺序安全）。

包 module `0aedacdf15bc9e650f4e678f25b556046ebb195318fe04e24aa8271246a26613`（133840B），
trigger `7888d7e44156c1ad6e1dab0c6d30cf69872e0ed599ec000c8db5f3d50606b4e2`，dry-run 11/11 PASS。

**待真机判决**（按优先级）：① RAMFX 菜单标签读数（stock 还是 420）② Standard 200M 录一条
（重启=A 死/按约定回退；420=成功；422=应用机制问题）③ OG 联动后测。

## 200M 4:2:0 描述符转换——实验终局：证死，已回退（2026-12-22 终审）

**真机判决（用户回执）**：RAMFX 菜单标签显示 `200M 4:2:0 10bit`（补丁确认在位，
应用机制无问题），Standard 模式不开 OG 点录制**即重启**。原厂 Standard 200M 422
是出厂功能绝不自重启——故重启必为转换所致，**帧格式错配理论证实**：

菜单值 8 把采集管线端到端配成 422（CP 帧格式、平面布局均由录制模式的色度配置决定，
该配置不在 av-cam 编码器描述符里），编码器描述符被转换后按 420 期望——开录即内存
错配崩溃。**描述符字节转换改变不了管线色度，此路根本不通，不得重试。**

与 value9 死路并列入库：**200M 420 在 FX30 上唯二试过的路线（键值借用、描述符转换）
均已证死**。理论残余路线（找到并改装菜单值→CP 色度配置的下游映射）属开放逆向世界，
按用户决定不投入。200M 420 需求正式关闭。

**已回退（本包）**：
- hs200m 转换全部移除（constructor/apply/probe/动态标签/targets）——quality.c 287 行
- OG 兼容四件套还原：`qualityhs50` 回 `{12,21,26}` count3；hs50og 表撤 200M 行回 3 行；
  归一化 `{8,8}`→`{8,12}`（开 OG 200M 再降 150M）；native-guard 恢复 200M 行 inhibit
  （row_hooks 4 行）+ `hs50_quality_allowed` 除 8
- 200M 恢复原始语义：Standard 原生 422 可用；OG 隐藏/降档/拦截（与 100M 422 同待）

包 module `6c2605be980e25b5193c89cfbcbb34c489cfbfc2898c8880c24266d42077c843`（129784B），
trigger `6784dc5a17ec5962dd213bc5519553b3968c3eea09bf8dcc99eaacd4ec9b6411`，dry-run 11/11 PASS。
包内含此前的稳定成果：帧率行级限制+29.97 关门、5.7K libmpr 修复、guard 同值放行修正。

### 2026-12-25：OG 拍摄后重启 Video Mode Check + Reset Playback Failed 修复（构建与离线测试通过，待真机验证）

- **症状**：完成 OG 拍摄后关机再开，RAMFX Video Mode 显示 `Check` 且 OG 行不可选；Reset 报 `Playback Failed`。
- **根因**：Warm boot/重启后 av-cam/CP 侧补丁字节仍可能保留，但模块侧事务状态复位为 `attempted=0`。`restore()` 只按 `attempted` 位图回滚，变成空操作；enable 路径又把“非 stock 基线”判为 foreign 并拒绝，导致既不能开也不能关。播放补丁同理：逻辑状态丢失后，Reset 只走正常事务，混合/残留字节会直接失败并中断 OG 恢复。
- **OG 恢复**：`og4-cp-adapter.c` 新增 `adopt_target_stages()`，只在显式选择 Standard/关闭 OG 时探测 live 字节；对完全命中 stock/target 的阶段采用其 attempted 位并进入 recovery，再由既有逆序 restore 清零。先按当前 4K/5.7K 变体探测，若没有任何目标阶段且非全 stock，再试另一变体；未知/混合字节仍拒绝写入。`og4-profile.c` 移除“未拥有且 mode 非 0 就提前 -81”的分支，让显式 restore 能走到 live 探测/回收路径。
- **Playback 恢复**：`og4-playback.c` 新增只读 `ramfx_playback_peek()` 和 `ramfx_playback_normalize_stock()`。Reset/恢复 Video 时先读 live 状态：全 stock 则清理逻辑状态；已知 active 状态先走原有有序开关；失败或逻辑状态已丢失时，新增 recovery 只接受 stock/target 两种值，按 geometry→decoder 的既有安全顺序写回 stock 并逐字回读，最终重新分类。任一未知字节不写并保留现场。`menu-recording.c` 不再让 playback 失败阻断 OG/OS 恢复，仍会把 playback 错误作为返回原因。
- **验证**：`test-playback.c` 新增 stock/目标混合态归一化、未知字节拒绝、decoder 混合态恢复用例，120+ 场景通过；`test-playback-menu.c` 新增外部残留 playback、混合态归一化失败仍继续 OG 恢复、未拥有且 live 异常但不可证明归属时保守跳过的用例，exact/non-exact 两种编译均通过；完整 `build-camera.sh` / `build-package.sh` 通过，GLIBC 最高 2.17。
- **包（prebuilt/fx30-6.01）**：module `1f2ea7b2798ab8d675bc39ea00283557cb0110306df5694b2e0881ab4bfafb96`（142072B，分片 61440/61440/19192），trigger `d5ff4e39bdba99168fc90ebe50859d972d39ce28360403c4d450b27c5c82faf4`（11800B）；manifest/重组/trigger 模块 SHA-256 绑定与离线包校验通过。
- **注意**：本包同时把工作区已完成的 `og57-data.h` validator 行剔除版本（END57 20854→20826）同步进 WSL 构建源，module 尺寸因此较上一包增加；未改 `pilot/`。真机需验证：① OG 拍完关机重开后 Reset 能恢复 Stock 且 Video Mode 回到可选；② 4K OG+PB 重启后 Reset 不再报 Playback Failed；③ 5.7K OG 拍摄/回放不受影响。

## 200M 4:2:0 retune 复活包（色度转换证死后的正路，2026-12-25）

**背景**：色度转换（422→420 原位改装）真机证死——补丁确认在位（菜单标签证明），
Standard 模式开录即重启，根因为管线色度配置不在编码器描述符内、错配致命。
按用户拍板恢复 **v1 率控改装路线**（当时建包未上机即被转换路线替换）。

**机制**（与上游 A6700 hs50_bitrate.h 同构）：牺牲 HS 50p/59.94p 原生 45M 4:2:0 档
（value 26，菜单仍显示 45M），把其六份 class-35 profile 的率控 24B（+0xac..+0xc3）
改写为原生 200M 4:2:2 class-21 的 donor 参数。**coherent 420 端到端**——菜单值、
管线色度、编码器色度全部一致，色度转换撞过的错配墙物理上不存在。

**离线核验（stock av-cam.bin 逐字节）**：
- 4 份 donor（101514/101520/101515/101521）的率控 24B **完全相同** → 单字节串通吃
- 6 份 target（102106/101818/101820/102107/101819/101821）的 stock 24B **完全相同**
- **level 字节 +0x9e donor/target 均为 0x99**——v1 悬念的 level 超限不成立，
  原生 200M 本来就用此 level，"只改 24B"方案被数据完全背书
- OG 设计对这些 profile 的写入仅 +0x06/+0x38/+0x56/+0x8c/+0x9e 几何，与 +0xac 率控**零重叠**

**实现**（quality.c 末尾合并段，守卫同前代已验证模式）：constructor 自举 +
quality_apply 入口 + OG 激活事务后三处重应用，幂等；key 校验 + stock 24B 校验 +
回读校验，任何不符跳过；stderr `FX30_RAMFX_HS200M retune patched=x already=y skipped=z`。
og4-profile.c 同步外部声明与激活重应用（用户 ramfx_og4_status 修复保留）。

**已知外观缺口（v2 尾巴，不阻塞验证）**：菜单/码率显示/剩余时间仍按 45M 算
（libmpr 三处常数 FX30 偏移待逆）；23.98p 梯子（100/50/30M）未动。

**包**：module `34de6293edd9c974cff530bbe6fa5b6e9bb78112e7e8e2969273de8c98a4bf91`
（146168B，含用户 OG/PB 恢复修复），trigger `c87cb65f283115ac581e6be461983158b71cf6d985bf4f97a753dc198f4b628f`，
dry-run 11/11 PASS。

**真机验证**：HS 50p（PAL）或 59.94p（NTSC）画质选 **45M 4:2:0 10bit**（显示 45M 是正常的），
录 10 秒，ffprobe 查码率：~200Mbps=成功；~45Mbps=未生效；重启=编码器拒绝（上报）。
V60/V90 卡（CF-A 已证可用）。OG 50p HS 下同样选 45M 行即得 200M 420@2560——
这是最终目标形态，原生验证通过后再测。
**标签修订（同日追加）**：用户要求 RAMFX 菜单不显示原厂 45M——hs50/hs50og 表
value-26 行改为**动态标签**：`hs200m_probe()` 实时校验六份 profile 率控块，
在位显示 `200M 4:2:0 10bit`，未生效回落 `45M 4:2:0 10bit`（原生菜单标签不受影响，
libmpr 字符串未动）。包 module `a23c1eca98467eccad636d453ab4c047b60f74a2853bf6fca3b1758b39820577`，
trigger `5e21109ae2d815e77846e0007a4832f78d59546677fb3d624233bbf627db5a99`，dry-run 通过。

## 2026-12-25 — 45M/200M 运行时可逆切换（用户要求"保留45M 允许ramfx切换"）

retune 是双向可逆写（stock/donor 24B 均存档），实现为 RAMFX 菜单开关：

- **路径**：RAMFX 菜单 → Recording → `HS 45M Rung`（新增第 6 行）→ 两行选择
  - `200M 4:2:0 10bit` —— 写入 donor 率控（retune）
  - `45M 4:2:0 10bit` —— 写回 stock 率控（恢复原生）
- **机制**（quality.c）：`hs200m_mode` 静态状态变量（默认 1=retune，RAM-only 每次导入复位）；
  对称守卫重写 `hs200m_rewrite(from,to)` 双向共用（key 校验+源字节校验+写后回读，任一不符跳过）；
  `ramfx_hs200m_sync()` 按 mode 重放期望状态——constructor/quality_apply/OG 激活三处 hook 全部改调 sync，
  **用户切回 stock 后不会再被 hook 强行重贴 200M**。
- `ramfx_hs200m_select(mode)` 菜单 API，失败返回 "HS200M rewrite incomplete"（finish_action 显示）。
- 标签链路自动诚实：Bitrate 子菜单行动态标签仍由 hs200m_probe() 实时校验内存驱动——
  切 200M 显示 `200M 4:2:0 10bit`，切回 stock 显示 `45M 4:2:0 10bit`，无需额外逻辑。
- 原生菜单仍显示 "45M"（libmpr 显示常数未动，已知外观缺口）。
- OG 兼容不变：value 26 在 OG 白名单内，OG 设计写入与率控块零重叠。

包：module 146168B `d700a099fd4037458285435134c50093bab2bf1e00b2752336ee2b38a3f531f5`，
trigger `32294167cfd19e036daeafaf7861bbf2d8398ed63ba3f42aa415f809b92968c3`，dry-run selftest 11/11 PASS。
**未真机验证**——验证点：① Recording 菜单出现 HS 45M Rung 行且两行可切；② 切 200M 后 Bitrate 行显示
200M 且录出 ~200Mbps；③ 切回 45M 后 Bitrate 行显示 45M 且录出 ~45Mbps（证明恢复真实生效）；
④ 切回 45M 后再做一次 quality apply/OG 激活，确认不被重贴 200M（Bitrate 行仍显示 45M）。

## 2026-12-25 5.7K 回放封死：反用解码补丁设计（用户已拍板方案 A，待实现）

**背景**：validator（0x222268）证非闸门（唯一调用方 0x2238ac 不检查其结果，
1/3/4 为分辨率分类码非准入许可）；删 2 行 validator 补丁的 og57-data.h 手术
对回放死机无影响（.so 已验证含新 blob，真机仍死机）。手术无害但无用，
保留与否未定（若录制正常可留）。真闸门在 av-cam 分类链或不存硬闸门，
追下去是开放式逆向，放弃。

**用户拍板的方案 A：反用解码补丁，把死机变成"开不了"**。

设计要点（实现时按此执行）：
- **目标位点**（av-cam create-ch，PB 同款，见 pb-data.h pb_sites_dec）：
  `0x21717c` stock {a2,8f,80,52}、`0x217188` stock {b4,8f,80,52}、
  `0x2171f8` stock {e2,8f,80,52}、`0x217204` stock {f5,8f,80,52}
  ——四条 mov 指令构建解码通道 id（0x47d/0x47f）。PB 把它们改成 0x47c/0x47e
  重定向到 8K 行；**本方案改为无效 id（候选 0xffff）使通道分配当场失败**，
  失败发生在解码启动前，不会 wedge 硬件。
- imm 在指令 bits[20:5]，实现时按 stock 字节改 imm 字段重算低两字节即可
  （参考 stock vs PB changed 的差分位置，正是 imm 低位）。
- **触发时机**：仅 og57 激活期间应用，随 OG 撤销还原。og57 下 PB 保证关闭
  （prepare_pair 跳过），无状态冲突；og57 激活期回放本来就是废的
  （comb 行已改 5760×3840，stock 片段也过不了分类），零功能损失。
- **写入机械**：照抄 quality.c hs200m 模式（/dev/mem mmap 0x217000 页，
  stock guard 校验 + 写入 + 读回 + 失败跳过），比 PB 状态机简单——
  不需要 PB 的多状态管理，只有"埋雷/还原"两态。挂入点：og4-profile.c
  apply_impl 的 want57 分支（apply 后埋雷、restore 前拆除）。
  ⚠ 注意 av-cam 页 0x217000 在 og 补丁窗口（0x390000+）之外，须独立 mmap
  AVCAM_PHYS+0x217000（参照 og4-playback.c pb_session 的映射法）。
- **未决问题（真机一轮定生死）**：通道分配失败后播放器是否干净报
  "无法播放"（可能优雅报错，也可能换种崩法）；缩略图等路径是否绕过
  create-ch（封不全的可能）。
- **阻塞性待测数据**（用户下次上机）：① Standard/原厂下点 5.7K 片段是否
  干净拒绝（决定埋雷只需覆盖 og57 还是全局）；② 剔除版 5.7K 录制是否正常
  （决定 og57-data.h 手术去留）。

## 2026-12-25 5.7K 回放封死：反用解码补丁已实现（待真机验证）

设计（见上条）已落地为代码：

- **og4-playback.c 新增 `ramfx_pb57_block(int kill)`**：/dev/mem 事务把
  create-ch 四个通道 id（pb_sites_dec 四位点，stock 0x47d/0x47f）改写为
  无效 id 0xffff（mov imm 字段重写，rd 保持 2/20/2/21）。
  - hs200m 式对称内存驱动改写：stock↔kill 双向、幂等、foreign 字节
    （如 PB 残留 0x47c/0x47e）跳过绝不覆盖
  - **关键复刻 pb_session 技巧**：映射 VA 必须与内核别名 PB_KVA+page
    2MB 同余（reservation+MAP_FIXED），否则 VIPT icache 上 ic ivau 打不中
    内核执行路径的缓存行；写完做 dc cvau + ic ivau 全线维护（dec_sync 同款）
  - fixture 构建中 asm 被 RAMFX_PB_FIXTURE 守卫剔除
- **og4-profile.c 接线**：og57 apply 成功后 `ramfx_pb57_block(1)`；
  4K apply 成功后 `ramfx_pb57_block(0)`（兼直切清理）；任何 disable 路径
  先 `ramfx_pb57_block(0)` 再 candidate_select(0)。全部 best-effort——
  埋雷失败不影响 OG 主功能（stderr FX30_RAMFX_PB57 行可查）。
- **验证状态**：aarch64 语法编译两文件通过、fixture host 编译通过、
  链接由构造保证（同一 link line）。**未真机**：通道分配失败后播放器
  是否干净报错、缩略图路径是否绕过 create-ch，两项真机一轮定生死。
- 注意：这是内存补丁非录制改动，拔电池全复原；og57 激活期回放本为零
  功能（comb 行已改），埋雷无功能损失。

**2026-12-25 真机定论：方案 A 证伪，已撤除（v1.0.4）**：用户真机实测——
og57 激活期点**任何**视频（含普通 4K/HD 片段）依旧死机。崩溃不在
create-ch 解码通道分配：要么在更上游的回放管线构建（og57 comb 行已把
整机视频管线改写为 5760×3840，回放模式进入本身即冲突），要么 0xffff
被当下标野访问。埋雷最好情况无效、最坏情况有害，`ramfx_pb57_block()`
及其全部接线已从模块移除（本条目保留作考古）。当前唯一纪律：5.7K OG
激活期不进回放、电脑回看。后续可行方向是"og57 激活期禁止进入回放模式"
的正向拦截，需先定位回放模式入口（新静态逆向，未做）。


**2026-12-25 终局：校验路径拦截真机验证成功（v1.0.4 正式版）**：正向拦截落地，
三轮迭代各证伪一层假设，最终方案建立在完整逆向之上：

- **失败机理终版**：og57 激活期点片段死机的真正受害者从来不是 5.7K 片段
  （它不过校验、干净报错），而是**普通片段**——它们格式合法、校验放行，
  回放启动后跑在 og57 改写的整机 5760×3840 管线上，几何冲突→死机。
- **迭代考古**：① libmpr 导出注册表槽位重定向——证伪（表在初始化时一次
  性解析，运行时补丁无效，播放照常启动）；② `ProcInIdlePbStart` 入口空操作
  （mov w0,#0;ret）——证伪（返回 0 被调用方当作启动成功，状态机等不到后续
  事件→软挂起，现象与死机相同）；③ 校验路径接管——成功。
- **终版方案**（og57-pbblock.c）：逆向发现 `ProcInIdlePbStart`（libmpr 6.01
  文件偏移 0xffa00）内部 0xffa8c 起就是格式校验循环（片段格式键 vs 12 项
  支持表，全不匹配走 0xffc34 投递错误事件 0x171——外机片段"无法播放"的
  原生路径）。补丁仅一条指令：循环入口 `lsl x3,x1,#4` → `b 0xffc34`，
  任何片段经固件自己设计的拒绝路径干净报错，状态机正确闭环。
- **生命周期**：仅在 og57 激活期经 /proc/pid/mem 应用（同进程时做 dc cvau/
  ic ivau 缓存维护），每次拆卸与每次进 4K 都在所有提前返回之前恢复——
  滞留=系统级回放瘫痪，实测教训。应用失败则整个 og57 激活拒绝并回滚
  （无保护不进 5.7K）。og57+PB 配对同步撤销：回放已禁，PB 只剩无谓扰动。
- **真机验证**：og57 内点任意片段→干净"无法播放"可退出；切回 4K OG、
  退回 Standard 回放完全正常；4K OG+PB 基线无损。v1.0.4 随此发布。


## 2026-12-29 HD OS 真机无效定位：应用时机改为 Still 前置（待真机验证）

用户真机反馈：RAMFX 菜单显示 OS 已激活但录制为普通 1080p。对照 pilot
（同补丁字节、UIPC 写入路径、真机可用）与参考实现
`fx30-6.01-1080p-oversample`（sen_dma_transfer 同款写入、冷启动后应用、
真机出片验证）定位：**补丁字节本身无差异，差异在应用时机**。

- 参考协议要求冷启动、CP RAM 干净后、**进 Movie 之前**经 USB 服务进程
  应用——此时 LiveGetMode/RecGetMode 的 HD 高帧率路径尚未执行，补丁落地
  后首次取指即命中新字节。
- ramfx 原门控 `*mode!=1 → "Switch to Movie"` 强制在 Movie 模式应用：
  LiveGetMode 已在进 Movie 时跑过，CP 侧模式结果/指令缓存处于旧状态，
  DMA 写入虽回读一致但执行路径不更新——表现为"激活但普通 1080p"。
- pilot 不受此限是因为其 code-range 写入走 UIPC handler，在 `cpsid i`
  下写入并统一 cache maintenance（`pilot/docs/p0-validation.md`），
  写入即可见性不依赖应用时机。

改动（最小集）：`modules/camera/os.c` `ramfx_os_select_current` 启用路径
`*mode!=1`（Movie）改为 `*mode!=0`（Still），提示 `Switch to Still`。
其余门控不变：expo!=2、fmt==8、region<=1、rate 白名单照旧；disable 路径
无模式检查，Still/Movie 均可关闭。`native-menu.c` 为旧文件不在构建内，
生产路径 `menu-actions.c`/`menu-core.c`/`menu-recording.c` 无需改动。

使用纪律（写入发布说明）：**冷启动后先在 Still 模式应用 HD OS，再进
Movie 录制**；若本次启动已进过 Movie，建议退出到 Still 稍候再应用
（等 CP 侧 movie 路径缓存自然换出，未验证）。已知边界：仅 NTSC 59.94p
有参考出片证据，PAL 50p 仅静态映射；其余帧率补丁路径未覆盖，维持现有
rate 白名单不变（与 pilot 一致），逐档真机验证仍待完成。
