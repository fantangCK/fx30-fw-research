# USB SSD 0.5.3 · FX30 6.01（本地，机身仍为 0.5.2）

**开发版，不能真机外录。** 按 [A7M4 Method 19](../../../reference/sony-a7m4-custom-firmware/methods/19-usb-ssd-recording/README.md) 分离 USB Host、原厂双槽媒体代理、菜单。录像由 Sony 原生管线处理，Pilot 不接收或封装编码流。不再使用 USB-LAN、原厂 Hotplug 状态机、Host LAB 或视频直写。独立[预录](../precapture/README.md)和照片副本不参与卡槽代理。

| 层 | 本地实现 | 仍缺的 FX30 接入 |
|---|---|---|
| 1A | [监督状态机](usbssd_daemon.c) + [本地服务](usbssd_service.c)：等待接入、定时检查、超时、撤销、休眠和命令互锁 | 独立进程入口、端口排他权、供电和方向控制、原值恢复及读回、实际事件源 |
| 1B | [代理接口](usbssd_daemon.h)：双槽映射、只读探卷、挂载回执、限界块读写和同步 | MediaDetect/MediaCommon 接线、原厂挂载回执、原厂录像与句柄计数、移除确认 |
| 1C | [菜单](usbssd_menu.inc)及[客户端](usbssd_client.inc)：查询、启停、选槽、弹出 | 只发送命令，不启动进程；没有服务时显示 `OFF: No SSD daemon` |

## 接管条件

1. 只允许待机、无打开句柄且排除电脑和其他 Host 时启动。先唤醒父设备和控制器，下一次独立采样必须确认端口归属和两级 `runtime_status=active`，才允许请求 Type-C 供电。单级仍休眠最多等 1 秒（本地保护值，未做实机标定）；未识别状态、提前出现 VBUS、取消或超时均不请求供电。已申请供电后若 PM 掉线，禁止在休眠时切换角色，排空超时进入 `RECOVERY`。端口归属、CC1/CC2、Source 和 VBUS 一致后才能选方向和启动 Host。未接盘时不占物理卡。不要照抄 A7M4 极性、私有 ABI 或补丁地址。
2. 枚举限时 4.5 秒；要求单一存储接口、USB 路径及磁盘身份一致、独占、可写、没有 Linux 挂载或其他原厂占用。稳定 300 ms 后由 [exFAT 检查](usbssd_exfat.h)在只读 fd 上读取 512 字节扇区裸卷或单个 MBR 0x07 分区，检查主备引导区、校验和、脏标志、FAT、根目录及关键元数据。不是完整 fsck，不修复、不格式化。
3. 只读检查通过仅允许挂载探测。还必须在 3 秒内取得**同一会话、卡槽、设备、分区和卷序列号**的原厂读写挂载回执，且读写 fd 与探卷身份一致，才是 `ON: Slot 1/2`。[FX30 槽位证据](media-mount-evidence.md)：Slot 1 → rm3（索引 2），Slot 2 → rm2（索引 1）。不改另一个槽。单次块请求最多 4 MiB，禁止越界写或改 MBR。旧句柄永不改投物理卡或新盘。
4. 录像中或文件占用时拒绝停用、弹出、换槽和主动休眠。异常断盘立即撤销可见性，禁止同步失联盘。正常卸载必须由适配层确认排空、同步和关闭，再按逆序撤销。撤销失败或超时锁定 `RECOVERY`，不重试。当前仅允许关闭或弹出后换槽；唤醒返回 OFF，不持久化、不自动重连。

## Type-C 申请与恢复（监督核心，非已部署功能）

- `read_policy` 在同一端口租约下重读稳定的完整策略及目标 ID；`exchange` 必须在写入点核对租约、现场前像与安全条件。缺少任一接口，启用返回 `-ENOSYS`，不唤醒 PM。两步均不再经过无前像参数的通用 `apply`。
- 申请前保存不可变前像，先登记可能有部分影响，再单次提交。1 秒内必须独立读到同会话更新的目标策略，否则排空。该时限为本地保护值，不是实测协商时间。策略已确认后才可等待插盘；策略回执本身不等于 Source、CC 或 VBUS。
- 撤销等原数据角色、空闲总线及有效租约。重读若已是前像则不写，仍是本次目标才允许单次恢复；外来策略、写失败或超过 3 秒排空预算进入 `RECOVERY`。之后需更新的原策略回执与端口空闲同时成立才恢复 PM。`-EAGAIN` 仅在撤销读未稳定时等待，绝不重发角色写。
- [状态机测试](../tests/test_usbssd_daemon.c) 使用模拟端口；[只读实机探针](../../tools/usbssd_port_cache.c) 只用于[原厂缓存及竞争者观察](role-evidence.md#port-cache)，不产生租约或策略 ID。真实机身的角色写入后端仍关闭，不能据上述测试开启外录。

## 0.5.3：兼容原厂双标志 Host 读数，不接管 USB-LAN

[PS1008 第二次对照](role-evidence.md#ps1008-lan2)实测 `USB_HOST=1 USB=1`。此前将其一律当作冲突。当前菜单要求两次稳定读取，核对原厂 extcon 提供者、FUSB 唯一 DRD=1、PORT1 两段均高、UDC 消失、A/A、父 `auto` + 子 `on`、总线可读且有根集线器，才显示 `Host A/A Auto/On P1:1`，预检 `Host in use`。缺项保持阻断；无总线证据的独立电源探针仍不推断 Host。观察值不是原厂会话所有权，不能单独用于外录或照片写入。

监督核心由适配器初始化时显式选择 PM 组合。默认仍要求 `on/on`；`SSD_PM_AUTO_ON` 只用于独立模拟租约的验证，不能由观察到的原厂会话自动选择或切换。已运行的 Host 拒绝启用。模拟通过不证明已能申请真实角色。机身包未替换。

## 0.5.2 机身读数

`System Diagnostics → USB Host Status` 按确认键刷新。非 Host 示例：`Dev S/S Auto P1:0`。Dev 指设备模式；S/S 或 A/A 为父设备、DWC3 的实际休眠或活跃状态；Auto、On、Mix、? 分别表示两级 power/control 都为 auto、都为 on、不同或未读全。A/A Auto 可能是恢复自动策略后尚未休眠，On 也不代表正在给 SSD 供电。P1 仅为 FUSB PORT1。

卡上包 `6878965DEED66690` → `632E7DF7CEEE961B`，仅替换 `pilot_usbssd.so` 和校验表，22 项回读一致，保留 Canvas 和菜单。未部署独立监督进程。重启后 SDB 确认运行包 `632E7DF7CEEE961B`，16/16 模块、USB SSD 12 项注册和七行布局日志正常。未目视验收菜单。

用户确认 E61 直连。该次启动中，在休眠及双级唤醒时分别触发 Beets 端口状态查询，两组均为 `Disconnected / Unknown / Unknown / NOT_CONNECTED`。A/A 前后 PORT1 均为 0，无 Host 或盘。已恢复 auto/auto 并确认两级休眠。未请求端口角色或供电，未写 SSD。[对照记录](role-evidence.md#beets-052)

## 0.5.1 只读供电诊断

- `System Diagnostics → USB Host Status`：按确认键刷新。非 Host 时显示如 `Device S/S P1:0`。`Device` / `Off` 是 extcon 角色；斜杠两侧为父设备和 DWC3 的 runtime 状态，`S` 休眠、`A` 活跃、`?` 未知。`P1` 是 FUSB PORT1 读数，不代表电流方向、连接对象或供电成功。Host 已开启时仍显示根集线器状态。`USB Disk Status` 单独检查磁盘。
- [一次性 SDB 探针](../../tools/usbssd_power_probe.c)和菜单复用[只读采样](usbssd_power.inc)，前者额外报告 `power/control`（`auto` / `on` / `?`）。`match=1` 仅表示两轮读数一致，`block` 是当前观察项，不是硬件授权或录像状态。探针不注册模块，不执行监督、供电或存储操作。
- 真机运行 `5EA97D71567B0089` 时，探针返回 `match=1 role=device udc=idle parent=auto/S child=auto/S PORT1=0 block=PM asleep`，同一会话先前 PORT1 为 1。未核实物理接线，不能用这两次读数当作已知空口与插盘对照。卡上更新至 `7C08562826F01CE2` 已完整回读。
- 0.5.1 重启后 SDB 确认包 `7C08562826F01CE2`，16/16 模块、七行布局日志及 USB SSD 12 项注册正常。待机基线（uptime 99.97 s）与用户确认 E61 已连接、灯不亮后（151.73–183.98 s）均为 `Device S/S P1:0`、UDC idle、Beets IRQ 4、VBUS0/1 IRQ 0，无 USB 总线设备或盘。接盘后两次 PM 计数中，父/子 active 时间保持 6420/6590 ms，suspended 时间继续增长。只读探针未触发唤醒；不能据此认定 CC 状态、供电方向或线材故障。未测试主动唤醒、供电或外录。
- 对照测试：待机、空口读一次，再直连 SSD 后读一次，记录灯和两项状态。不要启动 USB-LAN 或录像。

### 0.5.1 实机：独立 PM 唤醒与回退（不是菜单自动执行）

用户确认 E61 已接、灯不亮。上述同次启动 PID 519，AP 待机、CP 两次空闲、媒体无写入变化，UDC idle、无 Host/盘。单次 SDB 诊断在机身本地设置退出清理，先父后子，撤销时先子后父，只有已核对 `auto/auto` 和 `suspended/suspended` 的前像才执行。下列时间是 `/proc/uptime`，不是墙钟。

| 秒 | 操作或采样 | 策略（父/DWC3） | runtime |
|---|---|---|---|
| 407.62 | 前像 | auto/auto | S/S |
| 407.67 | 父设备唤醒 | on/auto | A/S |
| 407.91、408.08 | DWC3 唤醒、独立复查 | on/on | A/A |
| 408.11 | 撤销子、再撤销父 | on/auto → auto/auto | A/A |
| 408.36、410.07 | 策略恢复但尚未休眠 | auto/auto | A/A |
| 414.19 | 复查 | auto/auto | S/S |

两级 active 计数分别增加 5500、5430 ms。采样间隔只能约束休眠时间范围，不能当作精确延时。恢复判据应区分策略读回与延迟休眠，不能因恢复后短时仍为 `A/A` 重复写。检查点均未见 Host 或 PORT1 高，Beets/vbus1/vbus0 前后 4/0/0。后续[Beets 缓存查询](role-evidence.md#beets-051)未报告 CC 或 Source。无角色请求、无方向或 DRD 切换、无媒体操作。这是单次实验，不是生产端口所有权或恢复保障。私有记录 `pilot/local/sdb-usbssd-051-20261230-005241-26gua8ig/pm-once/`。

### 独立监督核心的策略保护（仅主机验证，未部署）

- 启动仅接受两级 `control=auto`，唤醒后要求两级 `on/active`、端口归属、角色未变以及本轮 `epoch/generation` 对应的可恢复策略前像。`SsdPolicy.id` 必须代表完整策略；零、默认角色或 Beets 的连接状态均不能代替。未实现该回读的后端不得申请供电。
- 恢复 Type-C 后，等待同一会话、同一前像标识、序号严格晚于恢复请求前已见样本的独立读回。还要确认 PORT1 低、没有 CC/Source、角色还原、UDC 空闲、无枚举或挂载，再恢复 PM。丢失端口所有权或排空超时锁定 `RECOVERY`，不重发。PM 恢复后独立核对两级 `auto`，不强求瞬时休眠。
- [主机用例](../tests/test_usbssd_daemon.c)覆盖无前像、错会话、旧回执、角色和电源未还原、PM 延迟休眠和回退失败。当前仍无能读出完整现场的实机适配器。交叉编译静态库不影响 SD 上的菜单客户端。

## 菜单与构建

- 七行界面，视频设置最后三项 `USB SSD Record`、`USB SSD Slot`、`USB SSD Eject`。模块列表共 12 项，索引 0–9 保留，10/11 为槽位和弹出。系统诊断仅显示只读状态。UI 超时不重发动作，刷新时核对盘身份。`Waiting for SSD`、`Checking exFAT`、`Ejecting` 均不是完成回执。
- `PILOT_USBSSD_LAB=1` 只选入 `pilot_usbssd.so`，需配套 `pilot_menu_ui.so`；不安装守护进程、不改 AP。旧的 `PILOT_USB_STORAGE_LAB` 只是构建别名。使用干净输出目录，不混装 `pilot_usb_storage.so`。
- 设置 `PILOT_A6700_SYSROOT` 后，在仓库根目录运行 `bash pilot/modules/usbssd/build-supervisor.sh /tmp/libusbssd.a`，仅交叉编译监督和代理核心静态库，并用相机 libc 做全量链接检查。**静态库不是可运行服务，不复制到相机。**
- `bash pilot/modules/tests/run.sh` 包含 [USB/照片](../tests/test_usbssd.c)、[监督及代理](../tests/test_usbssd_daemon.c)、[exFAT](../tests/test_usbssd_exfat.c)。均使用主机临时文件或模拟输入，不能证明实机供电、录像、持续带宽或回放。

## 照片外存（0.3.0 引入，0.4.0 调整绑定；未接入机身原片）

模块第 10 项。**原卡先保存，SSD 另存一份**。不改相机存储目标，不调用快门、不轮询 DCIM、不把预览帧或预拍缓存冒充原片。还没有 FX30 原片完成事件和稳定挂载的 SSD 目标提供方；此时菜单显示「未接入原片」，不能开启。以下只在模拟 USB 拓扑的 Host 临时目录中验证。

1. 受信任提供方先验证原片来源、机身状态、目录独占权和目标身份（见下方目录检查）。在工作线程以 `pilot_usbssd_photo_attach_v1(dirfd, &confirmed)` 绑定，非零值为会话 ID，模块复制目录 fd。新会话第一次按「照片外存」提示 `Press to enable`，再按开启。开关仅限本次绑定，关闭只阻止之后的文件，不中断正在写的文件。
2. 原卡每个文件完成后，由 I/O 工作线程调用 `pilot_usbssd_photo_save_v1(id, filename, data, bytes)`，同步借用不变的完整原片。文件名仅支持 ASCII 字母、数字、下划线、连字符和大写 `.JPG`、`.ARW`、`.HIF`，总长不超过 64 字符，最大 256 MiB。只核对常见签名，不解码、不重新压缩，不证明格式或内容完整。RAW+JPEG 按两个文件提交，不保证成对原子性。
3. 至多 16 MiB 一块，复用目标复核和独占写入。文件和目录同步、关闭临时文件后，使用 `renameat2(RENAME_NOREPLACE)` 将 `<filename>.part` 发布到同目录，再同步目录。目标不支持该操作、同名、磁盘满等均不覆盖；失败可能留下 `.part`。仅 `USBSSD_WRITTEN` 确认完成，`USBSSD_UNCERTAIN` 表示正式文件可能已存在，先人工核对，不自动重试。写入失败或目标变化使当前会话停止，菜单再按时显示错误；提供方须把失败通知 UI，不把上一次的开启提示当作成功。
4. 模式变化、拔盘、休眠或退出前停止投递并等待工作线程结束，在工作线程 `pilot_usbssd_photo_detach_v1(id)`，返回 1 才是解绑完成。再次使用、暖启动和冷启动均须重新验证并手动开启；无自动续写。真实文件系统、断电、连拍吞吐及恢复仍待验收。

### 目录检查（只限照片副本）

1. 调用方打开已选定、独占使用的私有目录（`O_RDONLY|O_DIRECTORY`，保持打开），
   通过 `pilot_usbssd_target_v1` 取得候选身份。目录 `st_dev`、`fdinfo` 的 `mnt_id`
   必须与唯一直挂的 USB 盘或分区一致；仅 `Host`、PORT1=1、总线/接口/驱动/速率/队列
   证据完整且非只读、非子树时通过。直接挂载只接受 `exfat`、`ext4`，以目录 `fstatfs` 复核内核类型、块数、块大小与只读标志。准备时必须有可用块，每块写入前按 `f_bavail`、`f_frsize` 核对剩余量；拒绝容量溢出或矛盾，最后一块恰好填满仍执行结束同步。容量检查不是空间预留。不接受 FAT32、FUSE 或未知类型。
   对同盘整盘和分区检查本进程 `/proc/self/fd` 链接（最多 2048 个目录项）；同盘已开、扫描失败或超限均拒绝。只识别规范节点名，不排除别名、其他进程或采样间隙内的操作，不代替提供方独占。`Preflight` 可单独提示 `Raw node open; blocked`。`No POSIX mount` 不代表原厂 PrFILE2 未挂载。详见[存储路径](role-evidence.md)。探测本身不授权。

## 历史：只见到 Host 控制器启动，后续曾卡死，禁止复试（2026-12-29）

早期直接翻转曾出现以下日志。后一次请求超时，SDB 断开，未证实安全恢复；不作为操作步骤或后端。

```
==>dwc3_drd_notifier(), event = 1
dwc3 f10c0000.usb: device exit        <- gadget torn down
dwc3 f10c0000.usb: host init          <- host started
xhci-hcd xhci-hcd.0.auto: new USB bus registered, assigned bus number 1
xhci-hcd xhci-hcd.0.auto: new USB bus registered, assigned bus number 2
Host supports USB 3.1 Enhanced SuperSpeed   <- controller capability only
```

Post-flip state: `extcon drd=1(host=1)`, `extcon0 state = USB_HOST=1`,
`/sys/bus/usb/devices/` shows usb1/usb2 root hubs, controller VBUS indication on
`USB_OTG_VBUS_PORT1`. Recovery is not guaranteed.

## StartHost(0) = -5：更正

[FX30 原厂注册与端口策略证据](role-evidence.md) 已推翻“只限工厂模式”。`libInfraUsbCmn` 有非测试注册与注销路径。当前 im.elf 映射中未见 `libInfraUsbHostStorage.so`，不足以确认是否执行过 PreInit，不能据 -5 猜测唯一根因。未在机身调用角色或供电控制。

## FX30 kernel-side facts (verified on device)

- `/usr/kmod/` ships the **entire USB host stack** and it is **already
  loaded** in normal mode: `xhci_hcd`, `xhci_plat_hcd`, `usb_storage`,
  `sd_mod`, `scsi_mod`, `usb_current`, `usb_buspwr`, `usb_beets`,
  `usb_portMonitor`, `usb_extcmd`, `usbg_*`. No insmod needed for
  mass-storage host.
- `/proc/udm/` exists with the same files as A7M4: `fusb` (DRD/role/
  orientation/VBUS readout + `drd_flip`/`typec_flip` writes),
  `usb_portMonitor` (mux/CC-lane select `1`-`8`), `usb_beets`,
  `usb_buspwr`, `upm_bootmode`, etc.
- `/dev/usb/` nodes present: `buspwr buspwric cur event gadgetcore
  kikilog otgcore portmon scsi sen ter usb_extcmd usbcore usbg_bspwr`.
- Sysfs paths identical to A7M4:
  `/sys/devices/platform/soc/f1080000.usbs/f10c0000.usb/power/control`
  (child DWC3, was `on`) and
  `/sys/devices/platform/soc/f1080000.usbs/power/control` (parent, `auto`).
- Platform devices: `f10c0000.usb` (DWC3), `f10c0000.fusb_dwc3regs`,
  `f1080000.usbs`, `soc:fusb_otg`. extcon0 = `soc:fusb_otg`.

## Historical interface observations (not module actions)

| A7M4 daemon primitive | FX30 status |
|---|---|
| `ioctl(/dev/usb/buspwr, 0xf20d, 2)` DRP_HOST / `1` SINK | `/dev/usb/buspwr` present; `usb_buspwr.ko` loaded — request number verified; role semantics and recovery unverified |
| Direct DRD flip | Retired after a hang; no storage session or recovery guarantee |
| `echo typec_flip > /proc/udm/fusb` | file present; orientation handling unverified |
| `/proc/udm/usb_portMonitor` `3`/`4` (CC1/CC2) | present, same command set |
| `power/control=on` parent+child DWC3 | paths identical |
| `/dev/sda` via usb-storage | [Stock USB-LAN: Fanxiang PS1008, `sda1` + `sda2`](role-evidence.md#ps1008-lan); no filesystem or Pilot mount verified |
| UASP (`uas`) | **no `uas.ko` in `/usr/kmod/`** — BOT only unless module built |
