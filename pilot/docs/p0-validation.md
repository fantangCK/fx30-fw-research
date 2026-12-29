# FX30 6.01 Pilot — P0 验证记录

2026-12-26，QEMU `pilot-real-20261226-162825-UQV3`，菜单测试框架，9 个模块加载。不是实机包。

## 离线复验

```sh
root=/root/fx30/fx30-qemu/runtime/analysis/menu-root
python3 pilot/tools/fx30_preflight.py "$root"
bash pilot/modules/tests/run.sh
cc -Wall -Werror pilot/modules/tests/test_guard57.c -o /tmp/guard57
/tmp/guard57 "$root/usr/lib/libmpr.so"
```

- SDB：WLAN 库哈希、三个工具文件、四个 Fsys 动态导出符合预期。未启动网络，未验证运行时符号可见性、认证、休眠及恢复。上游调试流量未加密；不随默认包分发。
- 5.7K：独立 Playback 模块在原厂错误路径前拦截播放，校验 RX 段、函数入口、分支与目的地；拒绝接管外部修改。仅在视频层和菜单恢复后解除保护。原始库测试只改内存副本，不执行播放器。默认构建拒绝进入 5.7K。未验证正在播放时切换、CP 录制、跨核执行、WBI、异常退出；不要用于实机。必须先确认播放器空闲和唤醒后保护仍有效，不能仅凭 Still 判定。
- 电源：在 guest 执行 `sh power-snapshot.sh`，分别保存人工操作前后输出。QEMU 报告 freeze/mem/warm，未提供 mem_sleep、成功/失败计数和 thermal_zone。boot_id、uptime、PID 仅为线索，不能单独区分 WBI 与冷启动。分别记录电源键、WBI、拔电池及原厂对照；禁止自动重放视频事务。
- LCD：对照本地 A7M4 Method 18，FX30 CP 四个注册项的名称指针和共同方法吻合。A7M4 增益、矩阵和三通道 Gamma 五个绝对地址在 FX30 CP 二进制中均无直接小端字面量，只有基址 0xf42a0000 出现一次。可能存在偏移寻址，不能据此确认或排除同布局。下一步追踪显示端消费者、LCD 路由与刷新事件，确认不影响 HDMI、录制和原厂 NV；不写入其他机型地址。

## P1 离线预览

`python pilot/tools/monitor_preview.py frame.png OUT`（Pillow、NumPy）。白框 16:9、青框 9:16；波形与伪色取原图全范围 RGB 显示亮度，分界码值 8/25/105/120/230/248。不是传感器曝光或 Log 标尺。未接入机内实时画面。自定义快门音、录像 AWB/AE 锁定尚未实现。

## 2026-12-27 CP UIPC 诊断补包（offline + SD 部署，未真机运行）

证据边界：AP flash 日志只有 `ap-*`；`pilot/local/flash-logs` 与 `pilot/local/device-state` 没有任何 `cp-install`/CP 状态记录。FX30 框架 DSO 反汇编确认 UIPC 状态地址为 FX30 的 `0x00B79A20`，因此 `PILOT_STATUS_IO(-5)` 不能用“框架机型编错”解释。CP DMA read 与 UIPC code patch 是两条路径；ADC14 表能读回不能证明 selector 可写。stock CP 接收路径没有 `0x7e` patch handler，`cp-install` 的 hook+handler 是代码区补丁前提。RAW selector（`0x457314`/`0x4aaa9c`）与 OG/HD OS 的若干 CP table 站点（如 `0xc79440`、`0xa7c2b8`）都落在 CP code range，因此 `cp_tables rc=-13` 与 RAW `status=-5` 有共同必要前提；这只说明二者可能同因，最终仍以 `CP_UIPC_V1` 的 file/runtime 实测为准。

已实现的防护/诊断：

- `pilot/modules/common/cp_uipc.h` 冻结 FX30 6.01 receiver-hook 与 624 字节 handler 指纹；只读比较运行中 CP RAM，不发送 UIPC 消息。
- `pilot_raw` selector 事务在实际写入前检查该运行态。缺失或 foreign 时 `stage=uipc-* rc=-9`，并记录 `no CP write attempted`；不发生 UIPC 写入，不覆盖外部状态。
- `System Diagnostics → CP UIPC Bridge` 同时读取 `/cp/cpapp-b.bin` 与 CP RAM，并向主日志写 `CP_UIPC_V1 file=<state> runtime=<state>`。该功能保留 Wi-Fi Log Start/Stop/Status 与既有配对配置。

验证与部署：

- `bash pilot/modules/tests/run.sh` 全部通过，包括 stock UIPC 拒绝、already-target 不需要桥、配对 selector 回滚及 CP UIPC 分类用例。
- AArch64 构建通过，两个变更模块最高 GLIBC 均为 `GLIBC_2.17`。
- SD 部署前完整备份：`pilot/local/sd-backups/20261227-001629-uipc-diagnostics/pilot`。
- `G:\pilot\pilot_raw.so` SHA256 `b83e60498bed13c018c5339831243a6ee1ec1b913d6a76c09599815d568a563f`。
- `G:\pilot\pilot_checks.so` SHA256 `28a30a07b6b67f0f3f5403699056330e0de4d6d55395b883571d300e036d6c1f`；卡上 `SHA256SUMS` 已同步，两文件逐项复核一致，`loglink.cfg` 未覆盖。

未验证/未完成：Windows 主机 `cp-check` 当时因 normal-mode 设备仍绑定 USBSTOR、缺少 raw USB access 而无法执行，未进行任何 CP 写入。若真机诊断显示 `Not installed` 或 `RAM stock/file ready`，仍需走正规 `cp-check → cp-writer-check → cp-install` 与断电冷启动流程；不得用模块内临时写入替代该流程。

2026-12-27 真机只读诊断第一轮：`CP_UIPC_V1 file=stock runtime=stock`。这直接证实 CP 固件文件和运行态都没有 UIPC v4 hook+handler，原 `stage=patch site=0 status=-5` 与缺少 CP 写入桥一致；它不是 ADC14 表解码失败、菜单参数识别失败或框架 FX30 常量错误。第一轮同时暴露模块 ABI 过严：相机框架的 CP API 没有本地头文件末尾新增的可选 `probe_uipc` 字段，旧检查要求完整 `sizeof(PilotCpMemApi)`，导致 `raw_bridge: inactive, no compatible CP backend`。已改为只要求到 `patch` 字段（`offsetof(..., write_async)`），host ABI 测试通过。修复版本地构建：`pilot_raw.so` SHA256 `c6ca8ce75bdd15e9fd63d9af8585abf12163f9a012eb4c2759819f7b3fedd944`，`pilot_checks.so` SHA256 `701bd7da2aaeda6c40a7f029c4e2b8f61c977d39fbf3b8fd05555c5b51b5cd2c`；构建时 GLIBC 上限均为 2.17。修复版已于 2026-12-27 00:30 覆盖写入 `G:\pilot`，写前完整备份为 `pilot/local/sd-backups/20261227-003027-before-uipc-abi-fix/pilot`，卡上哈希与 `SHA256SUMS` 逐项一致，`loglink.cfg` 未覆盖。

## 2026-12-27 fx30.py / pilot_flash.py upstream 流程对齐（离线，未连接相机写入）

本轮只更新本地 wrapper 与菜单，不修改 `pilot/upstream`：

- `fx30.py` Pilot 菜单新增 upstream 流程向导、patch-map runtime 核对和 USB 驱动管理入口；AP 成功后的断电要求修正为 upstream 的拔电池 ≥5 秒，CP 保持 ≥10 秒且无卡冷启动。
- CP 菜单提示与 upstream 一致：`cp-check` 必须确认 baseline 和全量 stock SHA-256；重新上电后的独立服务会话运行 `cp-writer-check`，必须看到 `RESULT=OK`、`cp_magic=0x4d44`、`cp_ro=0`、`wbi_status=clear`；然后才能在新的服务会话 `cp-install`。
- `pilot_flash.py` 增加 wrapper 级 CP 前置证据文件 `pilot/local/flash/cp-preflight.json`。`cp-install` 启动前强制核对最近一次成功 `cp-check` 与更晚的成功 `cp-writer-check`；缺失、顺序颠倒、非 baseline、哈希不符或 WBI 非 clear 都拒绝启动。`cp-restore`/`cp-repair-restore` 不受该门禁阻塞，保留恢复入口。
- Windows 相机操作预检现在把在线 `054C:0E0E` 仍绑定 USBSTOR 判为阻断，因为 upstream flash 必须从正常模式开始 raw USB vendor-control/bulk 握手；`054C:0336` 仍要求 WinUSB/libusbK，禁止 libusb-win32/libusb0。
- `map-check` 验证 FX30 runtime 块来自 upstream `models.json`：`/usr/lib/pilot_fx30.so`、`FX30PILOTFLASH\n`、`pilot_fx30_*` 符号；upstream FX30 `patch.json` 本身仍未修改。

离线验证：`.venv/Scripts/python.exe -m unittest tools.tests.test_pilot_flash_flow tools.tests.test_fx30_driver` 通过；`.venv/Scripts/python.exe -m unittest pilot.upstream.patch.tests.test_cp_flash` 通过。尚未执行任何 CP 写入；真机仍需按菜单第 19 项流程操作。


## 2026-12-27 RAW 切换重启定位与 atomic selector 修复（已部署，待真机验收）

证据：卡上旧日志中失败集中在 compressed RAW 切到 Lossless/Uncompressed 时进入 ADC14 mode 4；UIPC ready 的启动仍无新事务日志，符合 CP selector 写入期间硬重启。反汇编已冻结的 CP UIPC v4 handler 后确认其支持单条消息内多个 entry：先验证全部 entry，再在 `cpsid i` 的写入阶段连续复制并统一 cache 维护。原实现把 `0x457314` 与 `0x4aaa9c` 分两次 patch，中间存在毫秒级 sync/async selector 混合窗口；这被认定为当前最有证据支持的重启根因。

修复：`pilot/modules/raw/adc14.c` 改为单次 UIPC v4 批量消息写入两个 selector。每个 entry 为 2 字节（变化字节 + 原样第 4 字节），entry 长度 8 字节，保证两条 entry 对齐；写完仍做稳定读回，未知结果不自动重试。`pilot_raw` 保留 CP preflight 先于原生 RAW setter 的顺序，并补充 `-8` uncertain 时设置 `recovery_required`。

验证：`bash pilot/modules/tests/run.sh` 全部通过；`test_raw_selectors` 覆盖批量消息格式、两条 entry 同事务、拒绝/超时/发送失败、幂等和 foreign 拒绝。AArch64 构建大小 22120，最高 GLIBC `2.17`。部署备份：`pilot/local/sd-backups/raw-atomic-aligned-20261227-153002`。卡上 `G:\pilot\pilot_raw.so` SHA256 `62ddf8f1e1dd0876cbe8f8f223107aca7c81db76ae8a33b6b6e6e58a5b8818b2`，`SHA256SUMS` 中该行已同步。

边界：尚未真机验收，不能宣称重启已根治。卡上 `modules.json`、`modules/pilot_looks/config.json`、`pilot_looks.so` 与既有 `SHA256SUMS` 的预先不一致未改动，和本次 RAW 修复无关。真机只做一次 controlled test：拍照单张驱动、Compressed → Lossless/Uncompressed，观察是否重启；随后立即取回 `G:\pilot\log.txt` 与 `modules/pilot_raw/module.log`，不要先反复 power cycle。


补充（atomic 版真机结果）：用户反馈仍重启。新日志确认加载新包 `D67BA7B2F2C3391A`，但 RAW 模块没有任何 `deny/batch/linked` 记录，主日志在开机约 17 秒 UI 导航后截断。说明 atomic batch 不是充分修复，且失败可能发生在 hook 正确识别行号之前。历史 `row=4eeae190/48bf6190/4d10d190` 是对象指针样值，hook ABI 仍可疑。用户同时反馈 CL/OpenGate 似乎也无效，因此下一轮应按“共享 CP 写入传输/生效路径”处理，直接对照 RAMFX `transfer(1,d->phys,address,size)` 的 DMA 实现，而不是继续只调 RAW 业务逻辑。


## 2026-12-27 SDB FX30 移植（已构建并部署，待真机联网验收）

动机：RAW atomic selector 真机仍重启，且 CL/OpenGate 似乎也无效；三者共享 CP 写入/生效路径。SDB 不能绕过 `PilotCpMemApi` 或本身修复 CP 写入，但可在不反复拔卡的情况下做 CPMEM 读写、RUNSO 一次性探针、MOD 热加载和日志拉取，是解决共享 CP 传输问题的控制平面。

已实现：`pilot/modules/sdb-fx30/` 为 upstream `pilot_sdb` 0.2.1 的 FX30 本地移植，不修改 upstream。FX30 `libWlanResource.so`（56,464 B，sha256 `76fe66f7c763a452c2986514b3485a62791e7750d52ffa89b31b820e4cb9eb91`）符号与入口字通过 `verify_libwlanresource.py`；`startWlan` prologue gate 已对 `PILOT_MODEL_FX30` 启用。host startup gate 12/12 通过，Wi-Fi adapter host checks 通过。Ubuntu 24.04 cross headers 的 `__isoc23_*` 重定向由构建期临时 `features.h` shim 消除；AArch64 产物 77,112 B，最高 GLIBC 2.17，sha256 `3e78e467a03e98e6ff43f0dc1a161a7dc0cc4c3a5ed64cbd3061f3938a662293`。

卡上部署：`pilot_sdb.so` 位于 `pilot_menu_ui.so` 之后；`/pilot/modules/pilot_sdb/wifi.conf` 使用专用热点 `FX30DBG`、随机 16 字符 PSK、随机 48 hex token，`allow_shell=1`、`allow_exec=1`、`allow_reboot=0`、`fs_scope=pilot`、`wifi_mode=1`。部署备份：`pilot/local/sd-backups/sdb-deploy-20261227-155326`。`wifi.conf` 不入库、不记录到本文档。

未验证：真机 Wi-Fi driver bring-up、DHCP、suspend/resume、Fsys 运行时可见性、CPMEM/APMEM/MOD/RUNSO。当前 WSL 无 `qemu-aarch64`，trampoline qemu-user 测试未跑。卡上仍有既有 `modules/pilot_looks/config.json` 与 `pilot_looks.so` 哈希不一致，未在本次改动中掩盖或修复。


### 2026-12-27 当前卡上“修复尝试”二进制取证（分析中，未覆盖）

- `pilot_raw.so` 当前哈希 `388b28723ce6a432e1d2cae30e13da2142e8e29f4539db153854e9a41d4fa7bf`，与仓库 atomic 版 `62ddf8f1...` 同尺寸但 `.text` 多 0x60。反汇编对齐后确认唯一实质差异在 `raw_adc_init`：卡上版在成功/失败路径都加锁写 `cp`（失败时清空），属于线程安全/重入修正；没有改变 RAW hook ABI、batch 写 CP 或菜单逻辑。它不是重启根因的充分修复。
- 按 PT_LOAD 重新核对 appFw：`0x4406848+0x68=0x1e4fb88`、`0x44072a0+0x68=0x1e5336c`、`0x4407340+0x68=0x1e53818`，父表槽位正确；`0x1e4fb88` 也确实把 `x0` 直接传给 row mapper。日志中的指针样 `row=4eeae190/48bf6190/4d10d190` 因而表示该 callback 存在非确认行调用上下文或调用链参数并非总为 row id；不能简单把表址当作错误。
- 卡上 `pilot_opengate.so` 为 178,408 B / `8739e636...`，明显不是仓库 sync 版（155,688 B）也不是 15:53 备份版；已保存到 `pilot/local/analysis/card-current-20261227/`。未反编译前不得用仓库旧版覆盖，否则会销毁这次修复尝试的证据。
- OpenGate 日志 `cp_tables rc=-13` 表示 CP table transaction 写入/readback 某站点失败；`-74` 是当前 Sony 格式/fps 组合不满足 OG 前置；`-85` 是 HDOS 前置（Standard + XAVC S HD up to 60p）不满足。三者不是同一故障。
- CL 使用 `0x01329xxx`（高于 0x01000000）所以框架走直接 DMA，不走 UIPC；OpenGate 的 `0xc79xxx/0xa7cxxx` 落在 code range，走 UIPC code patch。RAW selector 也在 code range。CL 与 OG/RAW 不能归因于同一条 UIPC 路径。


## 2026-12-27 UIPC 传输分级验证工具（离线完成，未部署/未真机写入）

本轮重新核对 `G:\pilot\modules\pilot_raw\module.log` 的全部 55 个启动段，修正此前根因表述：早期 `stage=patch status=-5 rc=-7` 发生在 `CP_UIPC_V1 file=stock/runtime=stock` 或桥缺失时期，按当前代码路径并没有完成 selector 写入；UIPC ready 后的 atomic 测试没有任何 `linked/deny/batch` 事务日志，主日志在菜单导航阶段截断。因此“atomic batch 已执行但仍导致重启”没有被证据证明。旧 RAW command hook 的 `row` 指针样值和缺失事务日志仍然是更直接的疑点；不得把重启简单归因于 CP handler 或双 selector 混合窗口。

新增 `pilot/modules/common/cp_uipc_tx.h`，把 ADC14 历史后端与诊断菜单共用同一套 FX30 UIPC v4 消息构造/ACK 等待实现，并修正两个传输层问题：

- 不再在 `osal_set_msg_src` 后整块清零消息，避免破坏 OSAL 消息 ABI；现在按 upstream 只显式初始化 UIPC payload 字段。
- CP 状态回执是粘性的。模块私有序号若从 1 递增，可能把框架或其他 DSO 留下的低序号旧回执误认作本次 ACK。自定义客户端现在使用高位混合序号并在发送前避开当前粘性回执序号，并用模块内 mutex + `/tmp/pilot-fx30-uipc.lock` flock 串行化使用该 helper 的客户端。该锁不能串行化框架 `cp_mem` 内部操作，因此仍不能据此启用后台 ADC14 自动写入。

`System Diagnostics` 新增两个显式手动的分级验证项；不会后台运行：

1. `CP UIPC Probe`：发送 upstream 20 字节 size=0 v4/v3 探测帧。该帧按设计不选择任何目标写入；v4 handler 应返回 `PATCH_BAD_WIDTH(7)`。期望菜单 `Probe OK (7)`，日志 `CP_UIPC_PROBE_V1 ... ack=1 res=7 result=20`。
2. `ADC14 Echo Write Test`：只有本次 probe 已通过后可用。读取 ADC14 selector 当前 Stock/A000 状态，然后把**完全相同的两组 selector 字节**重新写入原地址。它不改变逻辑状态，但会真实经过 CP code-range DACR 写入和 cache maintenance；因此仍是受控高风险诊断，不是只读操作。期望菜单 `Echo OK unchanged`，日志 `CP_UIPC_ECHO_V1 before=<3|4> after=<同值> ... ack=1 res=0 result=40`。

验证：host fixture 覆盖 20 字节 probe、24 字节双 entry batch、sticky 低序号回执不得误 ACK、高位序号及 packed entry 格式；`bash pilot/modules/tests/run.sh` 全部通过。顺手把过时 `test_video_menu.c` 从旧四行开关模型更新为当前单枚举 Video Mode 模型，恢复 run.sh 回归门禁。AArch64 `pilot_checks.so` 构建 26,752 B，SHA256 `af4d72979e424b558627e2b864a508bfab41b3ce186dd1cff8a9a2e99084d5f3`，最高 GLIBC `2.17`；候选文件在 `pilot/local/uipc-transport-validation/pilot_checks.so`。`pilot_raw.so` 只读监测版重新构建仍为原哈希 `592e4c4eb8bbb7d56a424c7442c1ce0d6928ec0e8943683f81dbed9f4d71e1d6`，本次未改动其生产行为。

真机下一步必须先备份卡再仅替换 `pilot_checks.so`。在拍照待机、无半按、无录像、无回放/传输操作时先运行 probe；任何无 ACK、异常 reply、死机或重启都停止，不运行 echo。probe 成功后只运行一次 echo，并立即保存主 `log.txt`（当前诊断写到主日志，没有独立 `modules/pilot_checks/module.log`）。probe/echo 全通过也只证明 UIPC 传输与同字节 code patch 路径可用，不证明真实 A000 切换安全，更不证明 14bit ARW。实际切换前仍缺少 FX30 静态拍摄空闲门控，以及与框架 `cp_mem` 写操作的全局串行化证据。


## 2026-12-27 CP UIPC Probe 真机重启根因定位（SDB 取证，未再触发写入）

部署 `pilot_checks.so` SHA256 `af4d72979e424b558627e2b864a508bfab41b3ce186dd1cff8a9a2e99084d5f3` 后，清空 `log.txt`、`fuse.log`、`modules/pilot_raw/module.log` 并冷启动。用户先确认 `CP UIPC Bridge=Ready`，随后点击 `CP UIPC Probe`；相机立即重启。证据保存在 `pilot/local/adc14-logs/probe-crash-20261227-210751/`。

关键日志事实：

- 第一次启动中 `pilot_checks.so` 注册 8 个选项，`CP_UIPC_V1 file=ready runtime=ready`。
- 点击 Probe 前一行是 `btn_confirm in=1`；随后主日志直接 blank 并出现下一次 `Pilot startup`。没有 `PILOT_UI_OPT_ACT opt=CP UIPC Probe`，也没有 `CP_UIPC_PROBE_V1`。因此崩溃发生在 probe worker 完成并返回前，不是 ACK 结果误判。
- `/tmp/pilot-fx30-uipc.lock` 存在，说明 worker 至少进入了自定义 UIPC 客户端锁路径；但不能证明消息已经发出。
- 第二次启动中用户误点/继续点到 Echo；日志为 `CP_UIPC_ECHO_V1 before=-1 after=-1 seq=0 ack=0 res=0 result=-41`，即 `Run probe first`，没有执行任何 UIPC 写，也没有再次重启。
- 读取 CP 状态槽 `0x00B79A20` 当前为 16 字节零；这不能单独区分“handler 未执行”与“CP 已重置”，需结合下面的静态/运行码证据。

根因已定位到 FX30 CP handler 自身，而不是 ADC14 selector 内容、批量 entry、RAW 菜单逻辑或 probe 消息格式：运行中 CP `0x00B797C2` 的实际字节为 `bd f7 06 e9`，反汇编为 Thumb `blx #0xB369D0`。该调用本意是调用 Thumb 函数 `osal_msg_size`，但 FX30 `link.ld` 写的是 Thumb 符号值 `0x00B369D3`，实际代码入口在偶地址 `0x00B369D2`；SDB 只读回读显示该处为：

```text
0x00B369D2: cbz r0, ...
0x00B369D4: ldr r0, [r0, #-8]
0x00B369D8: bx lr
```

直接 Thumb `blx #0xB369D0` 会切到 ARM 状态并落到前一函数末尾 `pop {r7,pc}` 的半字/错误地址上，CP 几乎必然立即异常，表现为整机重启。A7C2 upstream `hook.S` 已明确记录同类问题：不能用 linker 生成的 `bl <absolute symbol>`，因为它会生成错误的 `blx`；必须用 Thumb bit=1 的寄存器间接 `blx r3`。FX30 `hook.S` 缺少这一修复，属于 FX30 CP UIPC 移植未完成的确定性 bug。

结论：

- 这次 Probe 并没有证明“20 字节 probe 消息本身危险”，也没有证明 ADC14 echo/selector 写危险；崩溃发生在 CP handler 调用 `osal_msg_size` 的第一条外部函数调用上。
- 现有卡内/CP 内的 UIPC handler 指纹虽然与仓库 frozen blob 完全一致，但该 frozen blob 本身有确定性入口调用 bug。今后不得再把当前 `file=ready runtime=ready` 解释为“可安全发送 UIPC”。
- 在任何修复部署前，不要再次点击 `CP UIPC Probe` 或 `ADC14 Echo Write Test`。

建议修复方向（尚未部署）：按 A7C2 的方式修正 FX30 handler 对 `osal_msg_size` 的调用。最小二进制补丁可把 `0xB797C2` 的 4 字节替换为 `ldr r3,[pc,#0x254]; blx r3`（`95 4b 98 47`），并在 handler 末尾现有零填充 `0xB79A18` 放入 literal `0x00B369D3`（`d3 69 b3 00`）；这样以 Thumb bit=1 间接跳转到真正入口 `0x00B369D2`。该修复仍必须先离线重建指纹、host 反汇编验证、更新模块 foreign 判断，再按正规 CP 备份/写入/断电流程处理；不得用 ADC14 或框架 cp_mem 的 UIPC 路径循环修复自身。


## 2026-12-27 RAW ADC14 write-sync 部署（用户明确要求，待真机验收）

前置证据边界：用户提供的 SDB 只读结果显示真机 `0x00B797C2` 已为修复后的 `95 4b 98 47`，且 UIPC 状态槽曾有 `magic=0x50544348 / cp_result=0` 的成功回执。这支持 handler 修复已生效，但仍不是完整拍摄写入链验收。本文档编写时主机到 `10.243.206.2:5555` 能建立 TCP 连接却在读取 AUTH banner 前被关闭，本轮未能独立复核 CP 状态。

实现：`pilot_raw` 新增构建模式 `PILOT_RAW_NATIVE_ONLY=3`，保留原厂 Sony 菜单回调，不恢复旧 command hook；后台 monitor 在稳定 still-mode 快照后执行 ADC14 selector 联动。目标策略按 RAMFX 正式版：Uncompressed/Lossless 且 RAW 输出在 Single 或 Continuous 下目标 A000；Compressed 或非 RAW 输出目标 Stock。`drive>1` 的 timer/unknown/other 状态仍只观察不写。写入前重新采样上下文、检查 selector live probe、要求 runtime UIPC ready，mixed/foreign 拒绝；两个 selector 以同一 UIPC v4 batch 写入，失败不盲目重试，uncertain/失败后 sync worker latch 停止。

验证：`bash pilot/modules/tests/run.sh` 全部通过；新增 `test_raw_syncwrite` 覆盖写入联动、Continuous 与 Single 的 A000 目标一致性、Compressed 恢复 Stock、foreign/mixed 拒绝和错误后 halt。AArch64 产物 18,040 B，SHA256 `d160c1e096dda5ee3232d56f3d82cadc38965b9742a4b5407157f7a05846aa3a`，最高 GLIBC `2.17`，无 TEXTREL，导出 `pilot_adc14_change/probe`。

部署：写前完整备份 `pilot/local/sd-backups/raw-write-sync-20261227-225738/pilot`；候选原件保存在 `pilot/local/raw-write-sync/pilot_raw.so`。已覆盖 `G:\pilot\pilot_raw.so`，卡上哈希与候选文件 cmp 一致；`modules/pilot_raw/config.json` 更新为 ADC14 write sync，卡上 `SHA256SUMS` 的 `pilot_raw.so` 与该 config 两行已同步。未改动 OG/OS/CL、modules.json 或 SDB 配置。

风险与验收边界：此版本仍然没有真实 shutter/capture interlock，稳定设置采样不是拍摄空闲证明；与框架 `cp_mem` 内部写操作的全局串行化也未证明。后台写入按用户明确要求和 RAMFX parity 启用。首次真机验收应在拍照待机、无半按、无录像/回放/传输时冷启动后检查 `modules/pilot_raw/module.log` 是否出现 `raw_native: Sony callbacks; ADC14 write sync` 与 `ADC14_RW ... state=44`；随后再做 Compressed↔Lossless 对照。若重启、状态 negative、`raw_sync: write failed` 或 selector foreign/mixed，立即停止并恢复备份中的 `pilot_raw.so`、config 与 SHA256SUMS。A000/Stock selector 生效不等于最终 ARW 位深已验收。

### 2026-12-27 — Pilot 视频单选 / 原厂设置联动（未上机）

FX30 6.01。旧包 SDB 日志：两次 `mode request rc=1` 后 `og apply failed rc=-73`，不是单选事件丢失。新候选 `pilot/local/video-native-test/pilot_opengate.so` 配合 video-picker-test 菜单和回放模块，冻结 SDK，`PILOT_OG57_LAB=1`。仅 host、AArch64 构建与哈希校验通过。

- 普通视频、Proxy 关、非 S&Q。记录标准模式当前制式、编码、FPS、质量。4K OG 保留合法 S/HS，否则选 S 4K；目标帧率不支持时 NTSC 23.98 / PAL 25（HS PAL 50）。HD OS 选 S HD，保留合法 ≤60p。5.7K 不自动改参，仍须 Still 和回放保护。跨增强模式先回标准。
- Sony 原厂菜单负责调整。4K OG 仅当另一编码已保存的 FPS 和质量也兼容时同时开放 S/HS；不写未激活编码的参数。进入前后检查格式、帧率、质量灰显、4K 回放及 5.7K 封堵。不同制式分别做短录制、读取素材，退出后对照 `Sony saved` 和原厂菜单。
- 快照仅限当前模块会话的活动组合，不还原全部非活动参数库。退出前不要关机、换制式或卸载模块。监控退出不后台写原厂设置；出现 -92 时回原制式、普通视频、关闭 Proxy，重新选择标准；仍失败按记录人工恢复。未验证休眠、暖启动、冷启动，不做 watchdog 重放。回退使用之前的 video-picker-test 同名模块。

## 2026-12-27 用户验收更新及 5.7K 默认入口

FX30 6.01：用户确认 ADC14 成功，取代前文“待真机验收”的功能状态。本次未提供成对 ARW 或具体拍摄组合，不外推到所有驱动模式。未修改 RAW 模块。

5.7K Open Gate（测试）默认允许选择，保留 Still 检查、回放封堵与恢复逻辑。显式 PILOT_OG57_LAB=0 可恢复旧门控。此变更不代表已确认真机 5.7K 录制、回放或 WBI 恢复。

### Pilot OG / Sony bank readback v2（G 卡已回读，机身未验收）

FX30 6.01，基线 69def6e + 工作区，`pilot/local/og-readback-v2/tests.log`。卡上仅更新 pilot_opengate.so（182720 B，SHA256 b70ceaf452808d381fef73f01830186c2267aaff787794762b2b237439537f8d）及其清单行。回退：从 `pilot/local/sd-backups/og-readback-20261228-080856/` 恢复模块和对应清单行。

启动核对 `ready (Sony bank readback v2)`。Movie、非 S&Q、Proxy 关，4K OG 切换后查 `4K Sony settings confirmed`；仅表示两次原生设置一致，不证明 LCD 或成片几何。按制式和入口允许集合复测 S/HS、手动 Still → Movie 重入及 Standard 恢复。-92 需在原制式普通视频下显式重选标准。未迁移原厂重载或 LCD 调用，菜单事务仍同步，不自动重放。未测录像、回放、休眠与冷启动。

## 2026-12-28 · OG v3 恢复状态与分包

卡上 v2 最后两次请求为 Standard -92、5.7K -92，未见后续恢复成功。先保留旧模块，在原制式普通 Movie、停止录制、退出 S&Q、Proxy Off 下选择 Standard，确认 native format/rate/quality restored 与 mode switched to rc=0；失败停止，不能将 CP stock 当作 AP 已恢复。

v3：跨活动模式先拒绝 -86；管线退出但 Sony 参数待恢复时不向其他模块报告 Standard，菜单以第五个只读状态标示 Pending，显式选择 Standard 才重试，恢复前两次快照须一致。未增加后台重放。此修改不会找回已丢失的旧进程快照。

Host 新断言先失败，修复后菜单、录制、导航、原厂描述表和 OG50 475 点/31 守卫回滚测试通过。WSL ext4 交叉构建五个 OG 模块，复用已验默认包其余九模块，五个 ZIP 内部校验与输出 SHA256 通过。见 pilot/local/og-v3/SHA256SUMS 和 og50-readback.md。default、movie57、hs50、order、proxy 各自独立。未部署；不以整包覆盖含 SDB 的卡。恢复时先确认 Standard 再换回备份模块与清单。50p 重启、422、5.7K Movie、代理、LCD 和温度未完成实机验收。

## 2026-12-28 · v4 单模块路由

仅 `PILOT_OG_UNIFIED=1` 启用。两表均拥有 0x3926e8，禁止叠加。Proxy Off 时 PAL HS50 使用 OG50，PAL S50 使用 order（仅实验，不证明 S50 配置完整）；Proxy On 使用基础 4K 表，非 50p 使用基础表，5.7K Movie 独立。入口双读、原生设置前预检、跨表切换拒绝，退出沿用入口表。不开放额外 422。Host test_og4_av、test_video_menu、test_og50_mode 使用 -DPILOT_OG_UNIFIED=1 通过，默认回归及 6.01 描述符通过。WSL ext4 完整包与独立编译模块一致，解压校验通过。产物 pilot/local/og-v4，SHA256SUMS 同目录。卡上 v2 最后为 -92，已备份至 pilot/local/og-v3/before-card，G 根目录仅暂存 .pending，未切换加载路径。旧版先在原制式普通 Movie、非 S&Q、Proxy Off、停止录制下显式 Standard 并确认 stock；异常停止。未验机，切勿以 Host 结果推定录制可用。

## 2026-12-28 · videomodel 5.7K LCD 单独开关

`PILOT_OG57_LCD_LAB=1` 与统一版组合构建，默认关闭。固定 Patch Kit 709800d5 的 ILME-FX30-6.01.toml 将 24/25p 5.7K 定义为 3:2；menu.c 对 TALL 使用 lcd32dsq_fx30_v1。Pilot 表同源，30 个站点及 32 个守卫不与 OG57_CP、OUT、GUARDS 交叠。进入前只读核对完整守卫及 stock，LCD 在管线最后提交、退出优先恢复，保留 58/57 回放封堵，不启用 5.7K 解码或回放补丁。守卫不符拒绝进入，不清除 HDMI 守卫。

WSL ext4 交叉编译、完整包解压 SHA、Host 默认及统一版通过；新增 LCD 守卫漂移、外来值、写失败回滚、30 项目标回读和恢复测试。产物 pilot/local/videomodel/variants/lcd57/。未验证实际 LCD 刷新及成片。G 盘最后一次成功切至 5.7K，恢复门槛未满足。保留旧模块，已将缺少 FX30 标记的菜单备份至 pilot/local/sd-backups/before-videomodel-rvwaein0 并恢复与旧清单相符的菜单。待旧版显式 Standard、核对 stock 后再迁移；失败停止，保留原模块和日志。

## 2026-12-28 · 黄绿异常与跨表菜单保护

G 卡唯一 MP4 为 20261228_C0604，HEVC 3840×2160 50p 420 10bit 1.44 秒，电脑抽帧未见同样异常，并非照片上显示的 C0606。新启动日志两次 S 25p（fmt=7 fps=3 q14，base）→ S 50p（fps=1 q8）出现 incompatible 和回滚 -92，第二次未见恢复。不能归因为 HS422 或证明文件偏色。先停录，普通 Movie、原制式、Proxy Off 显式 Standard，核对恢复；不得反复试写。

Host 复现统一版菜单错误允许 S25→S50；video_rate_ok 现与 setter 和 monitor 共用 route_matches，跨表帧率和对应质量项禁用。默认与统一版 Host、WSL ext4 交叉构建和包内校验通过，见 pilot/local/og-color-0606/。未部署、未验机、未开放 HS 422。此为保护修正，不是偏色根因修复。

## 2026-12-28 · 保留原厂兼容规格与 HS 200M 偏色防护

机主报告 PAL HS50 200M 422 10bit 取景与回放偏色。明确进入 4K OG 时遇到该组合拒绝 -97，不再静默改成 150M；不改变 Standard。成功进入且未由模块转换规格时，显式 Standard 双读一致、同制式、兼容的 Sony 组合保持原值；HD OS、自动转换与进入失败按原快照恢复。不写持久参数、不重放。Host 测试覆盖 S25→S50 保留、非 Movie 拒绝、重入、HS/S 同 ID 区分。WSL 完整包及校验见 pilot/local/videomodel/variants/keep；G 盘最后 -92，未覆盖。恢复前先用原模块显式 Standard；未证实偏色根因或跨重启记忆。

## 2026-12-28 · OG 重启选择记忆（不重放）

阶段 1：旧版 g_mode 是进程内状态；上游 709800d5 menu.c 的 want 与实际内存分离，Movie 进入时原厂初始化管线。写表及 Sony bank 确认不能证明实时 3:2。没有已验证的 Movie 内重建入口，未模拟拨盘、未增加后台写入。

阶段 2：PILOT_OG_INTENT_LAB 默认关闭，统一实验包开启。仅显式成功选择后写模块目录 og.pref，固定版本及冗余字节全长匹配、写后读回。Standard/HD OS 写 OFF。启动只读，待应用行只提示，需选择对应正式行重新预检；恢复待处理优先。无跨启动编码快照、无自动 CP/AV 写入。卡写失败可能残留旧提示，不能视为实际状态。

阶段 3：pilot/local/videomodel/variants/resume/，WSL ext4 完整包与默认模块，AArch64/GLIBC 2.17、FX30 导出、双 ZIP 逐项 SHA 通过。Host 默认回归（匹配导航 fixture）、统一版 AV、视频菜单和 PAL50 通过；含 4K/5.7K 偏好重读、逐字节损坏、截断、超长、写失败、读回不符、Standard 清除、-92 优先。未测真机冷启动/WBI/唤醒、实时显示及成片。G 卡最后 -92，未覆盖。先原版停录、普通 Movie 原制式 Proxy Off 显式 Standard，核验恢复再换包。验收时分别检查重启后待应用、显式选择、LCD、实际文件、退出再重启；异常停止，核实 Standard 后换默认包，默认包忽略偏好文件。

## 2026-12-28 · F / 机主授权 HS 200M 单档复测

仅统一实验版 PILOT_OG_HS200_LAB=1 放行 4K OG PAL HS50 q8 422 10bit，Proxy Off。原厂 bank_hs50 第 0 行 0x8；未改变 OG50 AV、内存排列、生成表、Proxy 路径或 5.7K。标准构建开关关闭。进入前、enforcement 和稳定回读记录 HS200 LAB，非录制成功证据，不采集 CP 崩溃转储。

Host 先复现 q8 被拒；改后验证目标行、禁用行异常恢复、两次采样、Proxy On/NTSC/5.7K/HS100 拒绝。WSL ext4 默认回归、统一版 AV/菜单/PAL50、AArch64 GLIBC 2.17、双包解压 SHA 通过。pilot/local/videomodel/variants/hs200/，SO f40822e32a8f2246a4527e6c28d19ca190173902cc572c38a82cda8ccbd7810a。未部署、未验机。旧卡 -92，先原模块 Movie > Standard 核实恢复。对照 150M 与 200M；偏色、报错或重启即停止，保留日志、原片及发生阶段。确认 Standard 后换默认包；恢复失败禁止反复尝试。

## HS 50p 100M 4:2:2 10bit 单档放行

原厂 bank_hs50 第三行 q16，与 200M q8 独立控制。PILOT_OG_HS100_LAB 默认关闭，统一实验包同时启用两档。仅 PAL 4K OG 的 HS50、Proxy Off，沿用现有 PAL 表，未修改生成表、内存排列或显示层。进入及质量菜单/监控共用 og_quality，自动回退仍优先 420。修正 PAL S 档误记为 HS 的日志。

先复现 q16 菜单拒绝，后验默认回归、100 单开、200 单开及双开 Host，含灰行恢复、双采样、Proxy/NTSC/5.7K 排除。WSL ext4 交叉编译、AArch64、GLIBC 2.17、FX30 导出和双包 ZIP 逐项校验通过。产物 pilot/local/videomodel/variants/hs100/，SO 60e4bfc3c17833f66673006edd4cd1d84126c6bcd0a26a96fff679c2ee609b16。未部署，100M 未真机验证。卡一先旧版 Standard 确认恢复，再备份换版；核对 fmt=6 fps=1 quality=16 proxy=1，成片 3840×2560 50p yuv422p10le，异常停测保留日志，Standard 核实后回退原模块与清单。卡二仅素材。
### 5.7K HS 入口实验（FX30 6.01）

Patch Kit 709800d5 的 ILME-FX30-6.01.toml，5.7K takes：NTSC HS/S 24P，PAL S 25P。PILOT_OG57_HS_LAB=1 时 native_prepare_57 不再强制 NTSC HS 改 S，按目标格式核对质量表和两次读回；进入后仍锁编码，Proxy Off，回放保护不变。不修改生成表。HS 与 LCD 默认关闭，unified.zip 显式开启两者，保留 4K HS100/200 和 intent。

先复现 HS q16 被改 S，再通过 test_recording、video_menu、og4_av、og50_mode、guard57、原厂描述表和导航。温度 fixture 因缺少 lv_temp_read 等符号未纳入。WSL ext4 AArch64 GLIBC 2.17 双包解压校验通过，见 pilot/local/og57-hs/SHA256SUMS。未部署。真机需核对 5760×3840、HEVC、帧率、色度与实际画面，重启或偏色停止测试。恢复先 Standard 核对原生参数，再换回备份 SO 和清单，不用整包覆盖 SDB 卡。
