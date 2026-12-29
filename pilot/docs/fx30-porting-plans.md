# FX30 移植方案总集（基线：Pilot 官方 main 368e58e）

2026-12-24。上游 submodule 已从 `giggity-flip/Pilot-fx30` 切到官方 `Himpq/Pilot` 的 main
（`368e58e`，旧 fork 保留为 remote `fork`）。本文登记全部 FX30 移植方案的现状、
改动点、风险与验收标准。所有结论只基于仓库内可复验的文件与字节，未验证项明确标注。

## 一、机型支持现状

| 层 | A6700 (FW 2.00) | FX30 (FW 6.01) |
|---|---|---|
| 框架运行时（AP/CP 内存、代码区补丁、DT_INIT 引导） | 首发支持 | 支持：`targets/fx30/`、`models.json` fx30 条目、`pilot_fx30.so` |
| CP UIPC v4 补丁 | `a6700-cp-uipc-v4` | `fx30-cp-uipc-v4`（cpapp-b.bin sha256 `2877ba56…`，与本地 `modules/qemu/pilot-fx30-patch.json` 一致） |
| menu_ui 0.6.0 | 完整 | **声明支持但源码已无 FX30 分支**（见方案 A） |
| sample | 支持 | 支持 |
| video_modes / utils / sigma_ui / sdb / 其余模块 | 支持（多为实验态） | 未移植 |

`module.json` 里的 `devices` 只是元数据：`menu_ui` 声明了 fx30 但当前源码编译不出
FX30 版；除 `menu_ui` 与 `sample` 外，其余模块的补丁点全部是 A6700 固件地址。

## 二、方案 A：menu_ui 的 FX30 目标恢复

### A1. 现状与证据

- `modules/menu_ui/module.json`：`devices: ["a6700","fx30"]`，artifacts 映射
  `"fx30": "pilot_menu_ui_fx30.so"`。
- `modules/menu_ui/targets/fx30.h` 仍在（168 行），含全部 FX30 GOT/描述表常量：
  `APPFW_GOT_MENU_TABLE 0x4759AD0`、`APPFW_GOT_NONSETTING_ARRAY 0x47543B0`、
  `APPFW_GOT_LAYOUT_293 0x4714E28`、`APPFW_GOT_BTN_CONFIRM 0x4799DC0` 等。
- 但 `modules/menu_ui/pilot_menu_ui.c:6` 无条件 `#include "targets/a6700_fn.h"`，
  全仓库已无任何文件 include `fx30.h`；`build.sh` 没有模型分支。
- 回归来源：`637d5ba`（2026-12-19，sync sigma_ui）重写 menu_ui 时删除了
  `pilot_menu_ui.c` 中 17 处 `PILOT_MODEL_FX30` 分支。fork 版（`fork/main`）曾完整存在。
- 影响：`pilot/modules/build-sync.sh:13` 用 `PILOT_MODEL=fx30` 调上游
  `modules/menu_ui/build.sh` 生成 `pilot_menu_ui.so`，此链路当前必然失败。

### A2. 需要回填的 17 处分支（fork/main 行号）

| fork 行 | 内容 |
|---|---|
| 21 | 目标头选择：`#ifdef PILOT_MODEL_FX30` → `targets/fx30.h`，否则 `targets/a6700.h` |
| 184/194/202 | FX30 不使用 `tree_reg_entry` 数组（`g_tree_entry`、item/subitem entries） |
| 245 | FX30 额外保存 `g_orig_btn_back3` |
| 1396/1457/1488 | 可见性字节 `memset(desc+0x39,1,9)` / `+0x2b`（FX30 描述布局与 A6700 不同） |
| 1407 | 隐藏 293 列表 layout 的 2/3/4 项 |
| 2590 | `pilot_btn_back3()` 包装（FX30 三键返回） |
| 2597/2620 | `g_fx30_nonsetting_array[0x2000]` + `APPFW_GOT_NONSETTING_ARRAY` GOT 读取 |
| 2659/2692/2807/2828/2882 | 其余 FX30 专项路径（确认键、事件路由等） |

官方 0.6.0 仍保留 `pilot_btn_back_common`、`g_layout_293`、`hide_layout_item`、
`APPFW_ITEM_DESC_SIZE`，但已无 `APPFW_GOT_NONSETTING_ARRAY` 用法，需按 0.6.0
重构后的函数结构重接，不能直接整文件替换 fork 版本（fork 版缺少 0.6.0 的
ui_registry、Fn 菜单、i18n 等新能力）。

### A3. 落地方式

1. 在 `pilot/modules/menu-ui-fx30/` 建立 FX30 分支源（复制上游 menu_ui 后打
   FX30 改动），不改 upstream submodule；或用 patch 脚本在构建时叠加。
2. `build.sh` 增加 `fx30` 分支：`-DPILOT_MODEL_FX30`、marker
   `pilot_module_model_fx30`、产物 `pilot_menu_ui_fx30.so`、`PILOT_FX30_SYSROOT`。
3. `#include` 改为按机型选择目标头（参考 fork 第 21 行）。
4. 逐条回填 A2 表格分支，编译期用 `-Werror` 保证无漏改。

### A4. 风险

- 0.6.0 的 Fn 菜单/选项列表扩展 API 在 FX30 appFw 6.01 上的注册表偏移未验证，
  `fx30.h` 常量来自 12-10 的 fork 版本，需逐项与 6.01 appFw 字节核对后再用。
- 回填后若只验证"菜单能显示"不能代表参数可写；每个选项的 getter/setter 站点要单独验。

### A5. 验收

QEMU：启动后 console 出现模块加载记录、Pilot 菜单入口可见、模块列表/版本/i18n
正常、进入二级菜单不崩溃；帧验证用 `ppm2png` 查看菜单画面。真机前不宣称可用。

## 三、方案 B：视频功能移植

### B1. 现状

`modules/video_modes` 提供 7 模式互斥切换（Stock / 2K OG / 6K 420 / 1080p 6K 超采 /
3K OG / 4K OG / 5.76K OG）、码率档（2K 100p 三档、6K 多档）、切换保护
（`pb_guard`、`rec_guard2`）与视频降噪开关。所有站点都是 A6700：

- `video_nr.h` 三个 CP 站点：`0x76ce00`（CamNrv D840 store）、`0x380d90`
  （CAMNRS CalcParam）、`0x382710`（IsCamNrsDisabled），分 `NR_TIME` / `NR_SPACE`，
  菜单项 `Temporal NR` / `Spatial NR`（Stock/Off）。
- 尺寸/通道表全部 A6700：`al3k_tables.h`、`al6k_tables.h`、`cp_2k_og_tables.h`、
  `cp_1080p_os_tables.h`、`og3k_avdec_sites.inc`、`a6700_avdec8k_sites.h`、
  `a6700_dmmyc_sites.h`。

### B2. 分批顺序（按站点数量从小到大）

1. **视频降噪（优先级最高）**：只需在 FX30 CP 中定位 CamNrv / CAMNRS /
   IsCamNrsDisabled 三个等价函数。FX30 6.01 的 CP 镜像（cpapp-b.bin）已在
   `fx30-cp-uipc-v4` 中登记，可用同一套静态定位方法（字符串 + 调用图）找站点。
   这也回答了"FX30 视频是否默认降噪"：存在门控即可关，但必须先找到 FX30 站点。
2. **2K OpenGate**：需要 CP 尺寸表与容器修复（A6700 的 `1920×1280` 条目在 FX30
   编码通道表中不存在，不能照搬，见 `ramfx/docs/ramfx-history.md` 的 3:2 结论）。
3. **4K / 5.76K OpenGate**：依赖 AV 编码器 profile 与 libmpr 参数链。
4. **6K 420 / 1080p 超采**：改动面最大，最后做。

### B3. 前置与纪律

- 严格按 `AGENTS.md` 的 ramfx/pilot 分离：FX30 视频改动先在 `ramfx/` 完成静态
  校验与验证，通过后才移植到 `pilot/modules/opengate/` 或独立模块目录。
- 禁止猜测地址；每个站点必须给出原始字节、目标字节、保护范围与校验函数。
- Proxy 3:2 已确认无单一静态修改点（运行期数据链），不得把主记录补丁套用到 Proxy。

### B4. 验收

离线：站点字节校验 + 回滚测试；QEMU：帧验证与模式切换不崩溃；
真机：实际录制文件分辨率/码率/时长，`capture_verified` 未通过前不得宣称修复完成。

## 四、方案 C：SDB（Sony Debug Bridge）FX30 移植

### C1. 已核实事实

FX30 固件文件 `libWlanResource.so`（`qemu/output/dbg15/lib/`，56,464 B，
sha256 `76fe66f7c763a452c2986514b3485a62791e7750d52ffa89b31b820e4cb9eb91`）：

| 符号 | FX30 VA | 入口字 | 与 `pilot_wifi.h` 指纹 |
|---|---:|---|---|
| `wlanResource_res` | 0x566c | `7100201f 54000481 a9be7bfd` | 一致 |
| `wlanResource_sus` | 0x5ae8 | `a9bc7bfd 910003fd a90153f3` | 一致 |
| `_Z9startWlanbhh` | 0x7478 | `a9bb7bfd 910003fd a9025bf5 53001c16` | 一致 |
| `wlanResource_init` / `_Z8stopWlanb` | 0x54e8 / 0x7844 | — | 存在 |

SDB 用 `dlsym` 取地址并校验入口字（PIE），因此**不需要新的 hook 常量**。
芯片同为 QCA6174A（库内 `setPortToStartWlan_qca6174a`，驱动 `wlan.ko`/`wlanIrq.ko`，
固件 `qwlan30.bin`）。其余依赖：

| 依赖 | FX30 状态 |
|---|---|
| wpa_supplicant 控制通道 | `lib/netconf/bss.conf` 同为 `/tmp_network/run/wpa_supplicant` |
| wpa_supplicant / dhcpcd / iw 二进制 | 萃取树为 `bin/wpa_supplicant`、`sbin/dhcpcd`、`sbin/iw`（SDB 默认 `/usr/bin`、`/usr/sbin`，需路径探测） |
| Fsys 符号 | `lib/libInfraFsys.so` 导出 `Fsys_Open/Read/Write/Flush`，SDB 用 `dlsym(RTLD_DEFAULT)`，需运行时确认全局可见 |
| CPMEM | `fx30-cp-uipc-v4` 已定义，部署时需确认 CP 段实际写入 |

### C2. 改动清单

| 文件 | 改动 |
|---|---|
| `modules/sdb/build.sh` | 增加 `fx30` 分支：`-DPILOT_MODEL_FX30`、`pilot_module_model_fx30`、`pilot_sdb_fx30.so`、`PILOT_FX30_SYSROOT` |
| `modules/sdb/pilot_sdb.c:37` | `SDB_MODEL_ID` 增加 `"ILME-FX30"` |
| `sdk/hardware/pilot_wifi.h:478` | startWlan 入口字校验的 `#if defined(PILOT_MODEL_A7C2)` 扩为包含 FX30（字相同） |
| `sdk/hardware/pilot_wifi.h` | `/usr/bin/wpa_supplicant`、`/usr/sbin/dhcpcd` 改为候选路径探测（`/usr/...` → `/bin`、`/sbin`） |
| `modules/sdb/module.json` | `devices` 加 `fx30`，artifacts 加 `"fx30": "pilot_sdb_fx30.so"` |
| `modules/sdb/a7c2/verify_libwlanresource.py` | 增加 FX30 期望表（上面的 VA/sha），用于离线指纹复验 |

实现位置建议 `pilot/modules/sdb-fx30/`（复制上游 sdb 后打补丁），保持 upstream 不变。

### C3. 风险与缓解

1. **Wi-Fi 拉起路径**：FX30 stock 流程可能除 `wpa_supplicant` 外还依赖
   `wlan.ko` 加载顺序或 `/tmp_network` 目录准备。最大不确定项，需真机看
   `SDB_WIFI_UP start_wlan=0`。
2. **Fsys 全局可见性**：若 `libInfraFsys.so` 不是 `RTLD_GLOBAL` 加载，
   `GET/PUT` 失败（CPMEM/APMEM 不受影响）。缓解：探测失败时
   `dlopen("/lib/libInfraFsys.so", RTLD_GLOBAL)` 兜底。
3. **2.4GHz 单频**：FX30 只有 2.4GHz，吞吐低于 A6700/A7C2 的 5GHz；shell 与
   内存读写不受影响，SD 大文件拉取变慢。
4. **QEMU 无法验收**：客机无无线设备，`wlan0` 不存在，只能验证模块加载、
   配置解析与失败路径。功能验收必须真机。
5. **CP 补丁实际生效**：CPMEM 依赖 cpapp-b.bin 已被修补，部署脚本需确认
   不只写了 AP 段。

### C4. 验证流程

1. host：`modules/sdb/tests` 离线单测；
2. 离线：`verify_libwlanresource.py`（FX30 表）+ `build.sh` 产物 ELF 检查
   （`-Werror`、无 TEXTREL、导出 `pilot_module_model_fx30`）；
3. 真机：模块加载日志 → `SDB_HOOK sus=1 res=1` → `SDB_WIFI_UP start_wlan=0` →
   客户端认证 ping → `GET/PUT`（Fsys）→ `CPMEM`/`APMEM` 读写 → `MOD`/`RUNSO`。

## 五、暂缓模块

| 模块 | 结论 | 理由 |
|---|---|---|
| utils（FL2/FL3、滤镜、卡速绕过、关机合快门） | 暂缓 | 全部 A6700 地址；`utils` 与 FX30 需求重叠度需先确认 |
| sigma_ui | 暂缓 | build.sh 只接受 a6700/a7c2，且依赖 menu_ui 0.5.0+ |
| comp_photo / auto_recog / ai_wb / pilot_share / 6k / grid / handheld_assist / pplut_still / pilot_canvas | 暂缓 | 每个模块都是 A6700 站点表，需逐个定位 FX30 等价站点 |
| desqueeze / shutter_angle / Cine EI | 不移植 | FX30 原厂已有；见 [原厂功能边界](../modules/menu_layout/README.md#原厂功能边界) |

## 六、通用纪律与完成定义

- 不改 upstream submodule；所有 FX30 改动放 `pilot/modules/<name>-fx30/` 或 overlay 脚本。
- 地址必须静态校验后才写入（入口字节/注册表项），校验失败返回未解析状态。
- 每项移植的完成定义：离线校验通过 + QEMU 启动/菜单/帧证据 + 真机实测（录制类必须有成片证据）。
- 未验证项不得写入发布说明或向用户宣称"已修复"。
