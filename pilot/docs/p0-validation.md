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
