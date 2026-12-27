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

- `pilot/modules/cp_uipc.h` 冻结 FX30 6.01 receiver-hook 与 624 字节 handler 指纹；只读比较运行中 CP RAM，不发送 UIPC 消息。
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

离线验证：`.venv/Scripts/python.exe -m unittest tools.test_pilot_flash_flow tools.test_fx30_driver` 通过；`.venv/Scripts/python.exe -m unittest pilot.upstream.patch.tests.test_cp_flash` 通过。尚未执行任何 CP 写入；真机仍需按菜单第 19 项流程操作。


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
