# FX30 Open Gate 纯内存强制限制 — 设计/交接文档

> 写给接手实现的 AI/人。目标：在 Pilot 框架 opengate 模块中，用**纯运行时内存操作**
> （不写 flash、不改固件文件、不做 loader）实现 OG 录制模式的格式/帧率/码率硬限制、
> apply 前检查、菜单隐藏、S&Q 自动回退。
>
> 对象：ILME-FX30 固件 6.01，`qemu/firmware/rootfs/usr/lib/appFw.so`
> SHA256 `72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883`。
> 所有地址都是该文件的静态 VA/偏移，**换固件版本全部作废**。
>
> 证据分级标注：【核实】= 已反汇编/静态核对；【推断】= 有间接证据未验证；
> 【未决】= 必须重新逆向或 QEMU 验证。

---

## 0. 当前实现状态与已修正结论（先读）

`pilot/modules/opengate/pilot_opengate.c` 当前包含：preflight/正规化、apply 前设置快照、
失败回滚、setter hook、菜单行隐藏、150ms pthread 监视线程。普通版与 QEMU 测试版均能编译，
undefined GLIBC 符号上限为 `GLIBC_2.17`。运行时行为仍必须按 §8 分级验证，不能把编译结果
当成录制能力证据。

本文档早先版本有一个关键误判，已由静态反汇编推翻：

1. **【核实，高置信】`0x293dc78` 不是 Proxy leaf，而是 region/standard leaf**。
   它返回 cell `0x8322cb0`。S4K 帧率行可见性对该 cell 做互补判断：50p/25p/100p 行在
   cell==1 时可见，60p/30p/24p/120p 行在 cell==0 时可见；这正是 NTSC/PAL 过滤。
   真正的 Proxy leaf 是 `0x2935738`，返回 `0x831e884`；Proxy setter 使用
   `0x2935738/0x293574c` 这对 current/backup cell。region 语义仍需 QEMU 切制式做最后动态复核，
   但不能再按“它是 Proxy”处理。
2. **【核实】setter hook 拦不住 command 路径**。菜单选择一行时走的是
   parent+0x88 的公共 command envelope（0x1e4fc88），未必调 parent+0x80 的 setter。
   所以 hook setter 只是纵深防御的一层，**Layer 3 轮询是主防线**（§5）。
3. **【部分验证】行隐藏指针写入、fps 违例纠正和 25p 画质违例纠正已有 QEMU 内存/日志证据（§9.3）；
   原生菜单行隐藏的实际 UI 效果、proxy/fmt 纠正和 S&Q 回滚仍未完成验证。**

---

## 1. 为什么"纯内存"可行 — 核心事实

相机运行时，全部相关状态都在 **im.elf 进程内 appFw.so 的内存映像**里：

- 设置值（当前格式/帧率/码率/proxy/曝光模式）是 RW 数据段里的 u32 cell；
- 菜单结构（父项/行描述符）是带运行时 reloc 的静态表，含**函数指针**；在 FX30 6.01 上
  这些表实际落在 RELRO `r--p` 页，不是可直接 memcpy 的普通 RW 页；
- getter/setter 是 RX 段里的普通 ARM64 函数，可直接当函数指针调用；
- appFw.so 是 im.elf 运行时 dlopen 的，模块与其同处一个进程地址空间。

因此：模块 .so 注入进程后，**不需要任何内核态/文件态修改**，
`/proc/self/maps` 找到 appFw.so 的 load bias 后，读操作可直接进行；写设置必须走官方
setter，写 RELRO 菜单表指针必须通过 `/proc/self/mem`（并读回验证），不能直接 memcpy。
掉电/重启后全部消失，天然满足 RAM-only 红线。

### 地址模型

```
runtime_addr = appfw_load_bias + static_VA
```

- RX（代码）段：VA == 文件偏移；
- RW（数据）段：文件偏移 = VA − 0x10000（只在离线静态分析时用得到；
  运行时一律用 VA + bias）。
- load bias 求法（已在 burst/opengate 模块中验证过的模式）：
  扫 `/proc/self/maps` 中含 `appFw.so` 的行，取 offset==0 那行的 start 地址。

---

## 2. 三层防御架构（推荐整体照抄）

```
┌─────────────────────────────────────────────────────┐
│ Layer 1: apply 时 preflight + 正规化（一次性）         │
│   拒绝：S&Q 中 / Proxy 开                              │
│   强制：format=S4K, rate=24/25, quality 合法           │
├─────────────────────────────────────────────────────┤
│ Layer 2: 菜单层（OG 激活期间）                          │
│   a) 行可见性 patch —— 隐藏非法行                      │
│   b) setter hook —— 拦截直走 setter 的路径             │
├─────────────────────────────────────────────────────┤
│ Layer 3: 监视线程轮询兜底（OG 激活期间，核心！）          │
│   每 ~150ms 直读内存 cell：                           │
│   违例 → 调官方 setter 纠正；纠正失败/进 S&Q → 回滚 stock│
└─────────────────────────────────────────────────────┘
```

**Layer 3 是"纯内存"方案的核心**。因为 Layer 2b 拦不住 command envelope 路径，
Layer 2a 的隐藏也未必覆盖所有入口（快捷菜单/Fn 菜单/自定义键可能直接改设置），
只有轮询内存 cell 才能保证"无论用户从哪改，违例状态存活时间 < 200ms"。

---

## 3. 已核实的逆向数据

### 3.1 设置项 getter/setter/参数号 【核实】

getter 结构：加锁(0x2aa1b44) → leaf 取 cell 地址 → 读 u32 → 解锁(0x2aa1750)。
setter 结构：写 backup+current+dirty，然后调 0x275a768(param)+0x2759b70(param) 通知。
**写设置必须调 setter，不能直写 cell** —— 直写不触发通知链，UI/录制子系统不同步。

| 设置 | param | getter | setter |
|---|---|---|---|
| File Format | 0x399 | 0x1de69f4 | 0x1e34a58 |
| HS4K 帧率 | 0x39c | 0x1de727c | 0x1e498ec |
| **S4K 帧率** | 0x39d | 0x1de72f4 | 0x1e49870 |
| S HD 帧率 | 0x39e | 0x1de736c | 0x1e497f4 |
| S-I 4K 帧率 | 0x39f | 0x1de73e4 | 0x1e49778 |
| S-I HD 帧率 | 0x3a0 | 0x1de745c | 0x1e496fc |
| S4K 60/50p 画质 | 0x3a7 | 0x1de77a4 | 0x1e4a55c |
| **S4K 30/25p 画质** | 0x3a8 | 0x1de781c | 0x1e4a4e0 |
| **S4K 24p 画质** | 0x3a9 | 0x1de7894 | 0x1e4a464 |
| S4K 120/100p 画质 | 0x3aa | 0x1de790c | 0x1e4a3e8 |
| Proxy Recording | 0x3f3 | 0x1de976c | 0x1e3505c |
| Movie 曝光模式 | 0x418 | — | 0x1e365b0 |
| S&Q 曝光模式 | 0x419 | 0x1de9bac | 0x1e3663c |

### 3.2 leaf getter / 内存 cell 【核实】

leaf 是无参数函数，`return &cell`。调用 getter 即可读值，不必自己算 cell；
但 monitor 线程高频轮询时**直接读 cell 更便宜**（leaf 调用一次解析出地址后可缓存）。
已核实的 leaf：

| leaf 函数 | 返回 cell | 含义 |
|---|---|---|
| 0x2934928 | 0x831db70 | File Format current cell |
| 0x29349c8 | 0x831dbcc | S4K 帧率 current cell |
| 0x2934b80 | 0x831dd4c | S4K 30/25p 画质 current cell |
| 0x2934ba8 | 0x831dd78 | S4K 24p 画质 current cell |
| 0x2935738 | 0x831e884 | Proxy Recording current cell |
| 0x293574c | 0x831e888 | Proxy Recording backup/paired cell |
| **0x293dc78** | **0x8322cb0** | **NTSC/PAL region/standard（高置信，待动态复核）** |
| **0x294e2c0** | **0x875bdf8** | **still/movie/S&Q 分类单元**（hevc30 证据：值 1=movie） |
| 0x294e2d4 | 0x875bdfc | 分类相邻 cell，语义未决 |
| 0x294e2e8 | 0x875be08 | 分类相邻 cell，语义未决 |
| 0x2935d00 | — | Movie 曝光模式 cell |
| 0x2935d28 | — | S&Q 曝光模式 cell |

注意分类 cell 在 `0x875xxxxx` 区域（与设置值 0x83xxxxx 不同块），
可能是 BKID 种子/sysmode 区。region 不在该块，而在设置值块 `0x8322cb0`；
frame-rate row visibility 已经给出高置信互补证据。

**值语义【推断，必须 QEMU 验证】**：
- 分类 cell：0=still, 1=movie, 2=S&Q（hevc30 只证实 1=movie）
- Proxy：菜单行 dump 显示 val0=On, val1=Off（与通常枚举相反！）
- 格式：6=HS4K, 7=S4K, 8=S HD, 9=S-I 4K, 10=S-I HD
- 帧率：0=60p, 1=50p, 2=30p, 3=25p, 4=24p(23.98), 5=120p, 6=100p
- 画质：14=140M 4:2:2, 16=100M 4:2:2, 18=100M 4:2:0, 22=60M 4:2:0

### 3.3 菜单结构 【核实】

父项（静态表，RW 段）字段：+0x54=行数, +0x58=行数组, +0x64=model param,
+0x70=父显示 gate, +0x78=getter, **+0x80=setter**, +0x88=command callback, +0xa8=inhibition。
行 stride **0x98**：+0x00=ID, **+0x38=可见性函数（0x1e34708=恒真）**, +0x40=value,
+0x44=model, +0x48=command。

| 父项 | 地址 | 行数 | 行数组 |
|---|---|---|---|
| File Format | 0x43afa88 | 13 | 0x43663b8 |
| S4K 帧率 | 0x43d7398 | 8 | 0x43db120 |
| S4K 30/25p 画质 | 0x43f34a0 | 4 | — |
| S4K 24p 画质 | 0x43e9cb8 | 4 | 0x43eb888 |
| Proxy | 0x43e6078 | 3 | 0x43bc450 |

**行 value 映射已完整 dump【核实】**：file_format index0..12 的 value 依次等于 0..12，
因此 index7 确实是 value7（XAVC S 4K），隐藏其余 index 是正确的。fps_s4k：
index0..6 的 value 依次为 0..6，index7 的 value=8；index3=25p、index4=24p，
index7 也必须隐藏。proxy index0/1/2 的 value 为 0/1/2，菜单 val0=On、val1=Off
仍属必须 QEMU 复核的值语义。

### 3.4 RID（菜单标签覆盖用）【未交叉验证】

XAVC S 4K=0x021c690c, HS 4K=0x021c76df, S HD=0x021c7659, S-I 4K=0x021c70ba,
S-I HD=0x021c6b04, S-I DCI 4K=0x021c7336。menu_ui 有
`pilot_ui_set_rid_override(rid, text)` API 可用。优先级最低，可后做。

---

## 4. Layer 1+2 实现要点（已在 pilot_opengate.c 有初版，照此修正）

1. `og_prepare_settings()`（apply 时调用）：
   - 分类 cell==2(S&Q) → 返回拒绝；proxy!=Off → 拒绝；
   - 先快照 format/fps/两个 S4K 画质 bank；后续任何 apply 失败都用官方 setter 尽力恢复；
   - `fx_set(FX_FMT_SET)(7)` 强制并读回验证；
   - region==0 时只允许 24p，region==1 时只允许 25p；region 读出未知值时保守允许
     当前 24/25p，不在 {3,4} 则默认写 24p。该 fallback 只是防御未知初始化状态，
     不是推翻 region 高置信证据；
   - 画质非法（或值为 30 这类异类）时写 18（100M 4:2:0 8bit，最保守）。
2. 菜单行隐藏：把目标行 row+0x38 覆盖为 appFw 内部已核字节序列的
   `0x1dc1630`（`mov w0,#0; ret`），恢复时写回原指针。不要写模块内 `row_hidden`
   地址；模块 text 在高地址，原生菜单表不应依赖它。要隐藏的行：
   - file_format：除 index7 外的全部（静态 dump 已复核 index0–12 的 value 分别为 0–12）；
   - fps_s4k：index 0,1,2,5,6,7（保留 25p/24p；index7 的 value 是 8 而不是 7）。
3. setter hook：parent+0x80 槽位保存原指针后替换为模块内包装函数。
   包装函数内 `g_mode==VM_OG4K` 且值非法 → toast + 直接 return（不调原 setter）。
   **这层拦不住 command envelope 路径**，别指望它单独成立。
4. 这些 parent/row 指针槽在 FX30 6.01 的 RELRO `r--p` 页。直接 memcpy 会让 im.elf
   崩溃/停止；必须打开 `/proc/self/mem` 按运行时地址 `pwrite` 8 字节指针，再用普通
   进程内读回验证。失败时必须恢复已安装 hook 并中止 apply。

---

## 5. Layer 3：监视线程（核心，当前已有初版实现）

### 5.1 为什么必须做

- command envelope 绕过 setter hook（§0.2）；
- Fn 菜单/自定义键/触摸可能不走静态菜单行；
- 用户可在 OG 激活后直接拨模式转盘进 S&Q —— 这是**必须自动回滚 stock** 的场景，
  纯 hook 方案根本感知不到。

### 5.2 线程设计

```
pthread_create（GLIBC 需 .symver pthread_create,pthread_create@GLIBC_2.17）
循环：
  usleep(150ms)   // usleep 在 POSIX.1-2001 已废弃但 glibc 2.17 有；或 nanosleep
  若 g_mode != VM_OG4K 或 transition 进行中 → continue
  读分类 cell（缓存地址后直读 u32）：
    == 2 (S&Q) → 标记 need_revert，加锁调 transition(VM_STOCK)，toast 提示
  读 format/fps/quality/proxy cell：
    违例 → 调官方 setter 写回合法值（不是直写内存！）
    setter 写后读回验证；连续 N 次（如 3 次）纠正失败 → transition(VM_STOCK)
```

### 5.3 关键细节

- **互斥**：`transition()` 和 monitor 线程都可能改状态机，必须用 pthread_mutex
  保护 g_mode/g_busy 或一把大锁包住整个 transition。菜单 apply 回调也要进同一把锁。
- **防抖**：设置切换过程中相机自己也会瞬时写值，单次违例不要立即回滚；
  纠正用 setter 是幂等的，直接纠即可；只有"纠不动"才升级。
- **录制中怎么办【未决】**：录制状态 cell 未逆向。保守策略——monitor 发现违例
  先纠设置值（廉价安全）；S&Q 回滚只在确认非录制或无法判定时也执行
  （S&Q 下继续挂着 OG patch 的风险大于回滚风险，因为 S&Q 走完全不同的 sensor 路径）。
  更精细的做法需要先逆向录制中标志（线索：av-cam 状态/录制灯 param）。
- **cell 地址缓存**：线程启动时调一次各 leaf getter 拿 cell 地址存 static，
  之后直读，避免每 150ms 走加锁 getter（加锁 getter 与 UI 线程争锁可能引入卡顿，
  直读 u32 无锁、无竞态危害——读到的最坏是撕裂的中间值，下一轮会纠正）。
- **线程生命周期**：模块不卸载，线程随进程生死。g_mode 非 OG 时循环空转，成本忽略。
- **QEMU 风险**：QEMU 里分类 cell 值若恒非 2 不会误触发；但若 QEMU 模型缺失
  导致 cell 读回怪值，monitor 可能反复纠正打扰测试——加编译期/运行期开关
  （菜单里加 "enforcer on/off" 布尔项，默认开）。

### 5.4 S&Q 进入的其他入口【未决，可简化】

a6700 上游用 sysmode hook 在进 S&Q **前**同步 unpatch。FX30 的 sysmode 切换路径
未逆向。纯内存简化方案：不 hook，靠 150ms 轮询"进 S&Q 后尽快回滚"——
窗口期内用户来不及按录制键（人类操作 >>200ms），风险可接受，
但必须写进证据文档说明这是"快速事后回滚"而非"进入前拦截"。

### 5.5 QEMU-only 纯内存测试路径

QEMU 不执行 CP，正常 `og4k_apply()` 会在第一层 CP tables 失败，导致 enforcement 根本安装不上。
因此 QEMU 测试产物允许显式跳过 sensor/encoder/CP 层，只验证 AP 侧纯内存机制：

- 编译：`PILOT_OG_QEMU_TEST=1 ... build.sh <out>`；
- 运行环境还必须设置 `PILOT_OG_QEMU_TEST=1`，否则控制接口不生效；
- `/tmp/pilot-og-apply`：强制 `g_qemu_puremem=1` 并进入 OG（跳过 CP/encoder 层）；
- `/tmp/pilot-og-apply-full`：不跳过 CP/encoder 层，专门验证 QEMU 必然失败时的设置回滚；
- `/tmp/pilot-og-violate-fps` / `rec25` / `rec24` / `proxy` / `fmt`：用**官方 setter 直地址**
  写入对应违例，模拟绕过 parent+0x80 hook 的入口；不写设置 cell，不违反“设置只能经 setter”红线。
  proxy/fmt 注入会进入更完整的视频后端通知链，QEMU 中不适用（见 §9）；
- `/tmp/pilot-og-stock`：回 Stock。

该路径只证明 Layer 1/2/3 的 AP 内存状态机，不证明 CP、encoder、传感器或录制能力。
QEMU 测试二进制不得当作真机功能构建使用。

---

## 6. 构建与 GLIBC 红线

- WSL 内 `PILOT_A6700_SYSROOT=<提取出的完整 guest rootfs，例如 /root/fx30/fx30-qemu/runtime/analysis/menu-root> bash pilot/modules/opengate/build.sh`
- QEMU 测试版：`PILOT_OG_QEMU_TEST=1 PILOT_A6700_SYSROOT=<完整 guest rootfs> bash pilot/modules/opengate/build.sh pilot/modules/opengate/build/pilot_opengate_qemu.so`
- `.symver` 清单：dlopen/dlclose/dlerror/**dlsym**/**pthread_create**/**pthread_join**
  全部 `@GLIBC_2.17`（2.34 起这些并入 libc，不 symver 必死）。
- 验证：`objdump -T x.so | grep -o 'GLIBC_2\.[0-9]*' | sort -Vu | tail -1` ≤ 2.17。
- busybox guest 无 wc/tail/od；调试输出全进 /tmp/im.log。

---

## 7. 未决逆向项（按优先级）

1. **NTSC/PAL region 动态复核** —— 静态证据已高置信指向 `0x293dc78 -> 0x8322cb0`：
   PAL-only 行在 cell==1 可见，NTSC-only 行在 cell==0 可见。剩余任务是 QEMU 菜单切
   NTSC/PAL，确认该 cell 实际跳变；不再需要盲目扫描 0x875xxxxx。
2. **exposure 分类值语义** —— QEMU 拨档验证 0/1/2 对应 still/movie/S&Q。
3. **Proxy 值方向** —— QEMU 切 proxy 开关验证 0/1。
4. **RID 交叉验证** —— 在 appFw 中找引用这些 RID 的代码确认。
5. **录制中状态 cell** —— 用于精细化 S&Q 回滚策略。
6. **command envelope (0x1e4fc88) 分析** —— 若要硬拦截（不只是轮询纠正），
   需逆向其参数结构，判断能否按 param 分发过滤。可选增强，非必须。

---

## 8. 验证协议（严格按级取证）

1. 静态：python 重核对全部父项字段/行 value（脚本模式见 tools/fx30_elf.py）。
2. QEMU 菜单级：启动前 `wsl --shutdown` 等 10s；单实例；卡镜像 32KB 簇；
   SHX 命令格式 `SHX:`+hex；frame ppm/png 归档 `pilot/evidence/qemu-frames/`。先用 QEMU-only puremem 控制路径
   （§5.5）激活 enforcement，再看：apply OG 后原生菜单里 HS/S-I/HD 行消失、60p/30p 行消失、
   格式标签变 OG、proxy 置灰/不可开。
3. QEMU 功能级：用 `/tmp/pilot-og-violate-fps` 经官方 setter 注入 30p 违例，
   `/tmp/im.log` 中应依次出现注入状态和 `monitor corrected frame rate`；
   `/tmp/pilot-og-apply-full` 应失败并恢复 apply 前 format/fps/quality；
   进 S&Q 后模块应回 stock。
4. QEMU **不能**验证 CP/编码器/出片 —— 证据文档里分开写。
5. 真机验证另走 handoff 里的既有流程（verify-write-verify-rollback、拔电池等）。

---

## 9. 2026-12-12 QEMU 实证更新

### 9.1 `動画設定` 原生菜单路径在 QEMU 不可用

同轮 fresh boot 的严格 stock 对照（未执行 `/tmp/pilot-og-apply`，enforcement 未安装）
在 `画質/記録 -> 動画設定` 按 ENTER 时仍出现：

- ENTER press `rc=0`，release `rc=1`；
- im.elf `State: T (stopped)`，`Threads` 约 195，`SigQ` 高占用但无 pending signal；
- 后续按键请求不再被消费。

因此之前把该冻结归因于 row hiding/setter hook/monitor 是错误的。QEMU 缺少真实视频/编码后端，
原厂 `動画設定` 路径本身就会停止；该路径不能作为 fps/码率/420/422 的 QEMU 验证入口。
真机菜单是否可进入与此无关，不能互相外推。

### 9.2 visibility patch 写法修正

行 `+0x38` 不再写入模块内 `row_hidden` 地址，而是写入 appFw 内部已核字节序列的
`0x1dc1630`（`mov w0,#0; ret`）。这与上游 a6700 的菜单过滤做法一致，避免把模块高地址
text 指针塞进原生菜单表。RELRO 页仍必须通过 `/proc/self/mem` 的 `pwrite` 写。

### 9.3 已通过的 QEMU Layer 3 证据

在 `pilot-og-20261212-130432-BjLU`：

1. `/tmp/pilot-og-apply` -> `qemu control apply rc=0`，状态
   `mode=1 fmt=7 fps=3 rec25=22 rec24=22 proxy=1 region=1 expo=1`。
2. `/tmp/pilot-og-violate-rec25` 经官方 setter 写入 `rec25=16`（100M 4:2:2 违例）。
3. `/tmp/im.log` 出现 `monitor corrected 25p quality`。
4. `/simulation/menu-readmem /proc/230/mem 0x831dd4c 4 appFw.so` 读回
   `12 00 00 00`，即 rec25=18（100M 4:2:0），证明监视线程已用官方 setter 纠回。

此前 `pilot-og-20261212-121003-l1lD` 已验证 fps=30p 注入后
`monitor corrected frame rate`，并读回 fps cell=3。fps 与 25p 码率/色度采样 enforcement
在 QEMU AP 侧闭环成立。

### 9.4 proxy/fmt 注入边界

一次组合注入中，`FX_PROXY_SET(0)` 还未返回就使 im.elf 进入 stopped；由于 monitor 卡在
注入阶段，后续 fmt 控制文件未被消费。该结果首先证明 proxy/fmt 的官方通知链会触碰 QEMU
缺失的视频后端，不能用作 QEMU 违例注入手段；它不是 proxy enforcement 失败的证据。
proxy/fmt 的 monitor 纠正需要在真机或找到不产生后端副作用的注入方式后验证。

### 9.5 当前构建

- device `pilot_opengate.so`：65248 bytes，sha256
  `92c2b45f86bc5e6945a7e89eb3aed6f2b97e2f24e1fb2863ef304b973c192e04`
- QEMU `pilot_opengate_qemu.so`：69728 bytes，sha256
  `1869ce4031524aa074732e386d73c11f038b462ecc10d6b5d8533bb1a940922d`
- 两者最高 GLIBC_2.17、无 TEXTREL、pthread 符号绑定正常。
