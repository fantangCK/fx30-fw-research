# HS 25p/29.97p 解锁——ramfx 移植配方（2026-12-25 蒸馏自 reference/fx30-qemu hevc30 五文档）

来源：hevc30-menu/quality/consumers/mpr-matching/ntsc-seed-binary.md + patch-appfw-hevc30.py。
目标 appFw.so 6.01 SHA-256 `72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883`。
内存移植要点：RX 段 VA=file；RW file=VA−0x10000；内存中指针槽已重定位，写目标 VA 即可。

## 1. 菜单层
- 父 `0x43dd5a8`（model 0x39c）：`+0x54` count 6→8；`+0x58` rows 改指**新 8×0x98 数组**（原数组后无空槽，旧六行逐字节拷到位置 0,1,4,5,6,7）。
- 行结构：+0=ID、+0x18/+0x19 modal=1/1、+0x1b..+0x23 九产品列、+0x38 显示 cb、+0x40 value、+0x44 model、+0x48 command、+0x70 质量后续屏幕、+0x78 inhibition。
- 新行位置2=29.97p（ID 0x1048，value 2）：显示 cb `0x1e33b78`（NTSC 判据），inhibition 克隆读 `0x831dbc3`。
- 新行位置3=25p（ID 0x1049，value 3）：显示 cb `0x1e33950`（PAL 判据），inhibition 克隆读 `0x831dbc4`。
- 两行共有：产品列复制 HS24 行 `0x43df550` 的 `01 00 01 01 00 01 01 01 01`；model `0x39c`；command `0x173d`；+0x70=`0x1e55c84`（HS24 质量后续，不能为 0）。
- inhibition 克隆 = 原 HS24 的 56B `0x1e2f588..0x1e2f5c0`（原字节 `fd7bbda9fd030091f35301a9b3a30091e00313aa6ac9319405152c9414344039e00313aa69c83194e003142af35341a9fd7bc3a8c0035fd6`），+0x1c load 立即数改 decl 偏移 11/12，三个 BL（+0x14→`0x2aa1b44` lock、+0x18→`0x29349b4` HSdecl、+0x24→`0x2aa1750` unlock）按新址重编码。
- 身份登记：registry `0x4806ec0`(4166×8B, GOT `0x46fab70`)、owner `0x308def0`(4166×u32, GOT `0x478f5f8`)、cache `0x788f1c0`(4166×24B BSS, GOT `0x47546a0`) **三表全满必须整体迁移**到容量 0x104b 新数组：复制原项，0x1046/0x1047 指 DUMMY `0x431bb10`，0x79..0x7e 改指新数组行，0x1048/0x1049 指新两行；owner 新项 0x1048/0x1049 写 `0x21`、0x104a 写 `0x2a`；cache 全零（原 cache 后紧邻 secondary `0x78a7850` 不能原地扩）。改 3 个 GOT 槽+两条上限指令：`0x1dbcf14` `a0088252`→`mov w0,#0x104a`；`0x1dd1728` `c00882d2`→`mov x0,#0x104b`。**原三表原址字节不动**。
- 支持表：`0x37e5fac` 0→1（value2）、`0x37e5fb4` 0→1（value3）。

## 2. 画质下游（新率复用 HS24/PID 0x3a5 路）
- `0x379b1b6` `1e1e→0a0a`（setter 模型选择表）；`0x30d774e` `0a0a→0c0c`（file-format 后续页）；`0x3086a22` `f3f3→0505`（ENTER 分派表，VM 实测漏了按 ENTER 不开列表）；`0x37e62b4` `00→01`（产品支持第14条）。
- HS24 画质父 `0x43ece98` count 6→7，rows 迁移为 7×0x98，**新增 ID 0x104a = model14/140M422 行在最前**（文本资源取 S4K 140M 行 `0x43f4f50` 的 `0x021c6c86`，inhibition 克隆 `0x1e2e868` load 偏移 0x19→0x17 读 `0x831dce3`）。新率下 UI 显示 14/17/24/27，rate4 仍是 16/17/23/24/27/30。
- 3 处 BL→新 RX helper（480B chunk）：`0x1de507c`（父 gate，cmp w0,#4 换 BL，helper 读 `0x294e2c0` 曝光模式仅 MOVIE 时 rate 2/3/4 判真）；`0x1e55cac`、`0x1e55b3c`（两个 140M 422 确认点）。

## 3. exclusion（最重，不做则画质行互相打架）
- PRM META `0x31bbd50`：`+0xc2*8`=(0,0x39c) HS帧率；`+0x7e6*8`=(0,0x3a5) HS24画质。名称数组 `0x411b7b0`。
- 4 张标准归一化表各 +1 项 `(1,2,3)` 语义：headers `0x3dd8200`/`0x3dd78d0`/`0x3dd78e0`/`0x3dd7060`（count 字节 +8 处 02→03/03→04，6 个 header 指针 retarget 新 chunk）。
- 质量归一化 island：trigger `0x3d57d00+0xc2*16`、target `0x3d64310+0x7e6*16` 邻接表各 +1 项。规则：rate2/3 时 16→14、23→24；rate4 时 14→16。

## 4. 消费者 11 实例 × 4 处（偏移表见 consumers.py:37-49）
以 set_movie_rec_param（hook `0x2bec268`）为例：
- frame_table（如 `0x3932620`）7B `00 1b 23 23 1d 1f 21`→`14 12 0f 0d 0a 16 15`（rate0..6→20,18,15,13,10,22,21）
- frame+20 12B→`b frame+36; nop; nop`（04 00 00 14 / 1f2003d5×2）
- quality_rate_table+4（如 `0x3932740`）`6af76af7`→`10f710f7`
- hook 4B→B 新 80B dispatcher（raw2/3: 14→原 140M 叶 hook+0x528、17/24/27→+0x3c/+0x5c/+0x68；非新率重放 LDR 回 hook+4）
- **勿碰 S&Q 表 `0x39326ac`**。其余 10 实例：mode_transition `0x2bd8ba0` … eframing `0x2bff930`（详表在 reference/fx30-qemu/tools/patch-appfw-hevc30.py 编排的 consumers 组件）。

## 5. 编码匹配 convert2MovieMainParams
- `0x398d64e` `0a0a→5151`（rate 表 raw2/3 改读 [x29+0xa0] HS24 画质实参）
- `0x2e6c178` `sub w0,w0,#4`→B 新 80B dispatcher（w22∈{2,3} 时 14→`0x2e6c2d0` HS422 尾 VideoParamComb=7；17/24/27 重放 SUB；非新率回 `0x2e6c17c`）

## 6. 远端：`0x2319810` 首指令 B→新 RX 代码，SP−112 私有栈区构 7 项表（新增 (2,0x21,0x1048,5)/(3,0x21,0x1049,6)），调原 helper `0x231901c` 返 `0x2319828`。**不能只改 memcpy 长度**。当前值路径无需补丁。

## 7. 不用改的：setter/Backup/通知原链自闭合；制式 current=`appFw+0x8322cb0`。

## 8. 已知未知数（真机才能验证）
- **system-frequency 回调未找到**（8 轮调查无果）——VM 曾炸 `assert infra_wrapper_mpr.cpp:7972`；运行时可能在 raw2/3 断言。
- 编码器八组 HS30/25 tuple 匹配未证；三层编号陷阱：AP 15/13 ≠ DefStruct 3/2 ≠ model raw 2/3；`pconv::ConvertFrameRateToNumerAndDenom` libmpr `0x2c0e14` 3→30000/1001、2→25/1。
- 参考项目 recording_verified=false——**从未真机录出过**。

## 9. OG 叠加关系
- 5.7K/4K OG 编码器设计只覆盖 23.98p/25p 描述符；**NTSC OG 走 23.98p（rate4），29.97p 无 OG 描述符**。
- HS+4K OG 重启在 upstream 是 confirmed-unknown，与 25p 解锁独立。
- ramfx 门控已兼容：rate_allowed PAL rate3 / NTSC rate4 直通；guard hook 同值放行已修。

## 10. 200M 4:2:0 描述符改装（用户已拍板，donor=原生 200M 422）

- 路线：不借 value9（120p 键值，已证录时重启），**改装 50p 原生 420 低档位的码率参数**，donor = FX30 原生 HS 50p 200M 4:2:2（value 8）描述符的 HRD/CPB/率控字段。
- 机制参考 pilot/upstream/modules/video_modes/hs50_bitrate.h（A6700 已验证）：CreateCh `+0x10`/EncStart `+0x14` 码率枚举 + EncStart `+0xac` 六 u32（target/HRD/CPB scale-value 对，Rate=(value+1)<<(6+scale)，CPB 用 4+scale）；libmpr 三处常数表（GetVideoBitrate/writer kbps/MovieRemain bps）同步。
- 上游范例：24p/25p 把原厂 30M(vq=41)→200M、50M(vq=14)→150M；50p 把 75M→250M、45M→300M。**FX30 待研究：50p 420 各档（12/21/26）与 200M422(8) 的 CreateCh/EncStart 行定位**（av-cam 描述符表 0x392758 stride 0x90，参考 test-og57-50p.py 与 ogfile 设计的 descriptor 注释）。
- 牺牲档位选择待定（建议 45M=26）；25p 需独立行组；V60/V90 卡必备；发热未测。
