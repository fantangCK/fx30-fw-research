# usbssd — FX30 6.01 USB 外录只读诊断

截至 2026-12-29，实机仅确认手工切换后的 Host、双 root hub 和控制器能力，
见 [实机记录](../../docs/usb-ssd-fx30.md)。未确认 SSD 枚举、实际速率、可录目标或成片。
下方保留历史取证，旧文中的计划不代表当前实现。**所有外录判定均为 Blocked**。

## 接口

`PILOT_USBSSD_LAB=1` 仅选入模块。默认无控制线程、不读写旧配置；任一 ACTION
按需重采七个诊断行（默认索引 0–6；LAB 在前四行后插入两个控制项），非实时监控。休眠、WBI、冷启和热插拔后应重新读取。无自动重放。

| pilot_usbssd.so 注册 key（顺序固定） | 只读含义 |
|---|---|
| USB SSD Record | 阻断原因；即使 Host + RW 也仅 `Target unverified` |
| USB SSD Status | extcon 角色、探测错误、无盘/多目标/挂载标志及盘名 |
| USB SSD Disk | SCSI vendor/model 和整盘容量；不能由此区分 SSD、U 盘或读卡器 |
| USB SSD Transport | 最近 USB 接口驱动、设备协商 Mb/s、mountinfo 原始路径；不是写速 |
| USB SSD VBUS | `/proc/udm/fusb` 的精确 `vbus[USB_OTG_VBUS_PORT1]` 行；`PORT1=0/1/?`，不是电压、电流或供电方向测量 |
| USB SSD Bus | `Root` 根集线器数、`Dev` 非根设备数（含下级 hub）、`MSC` 类 08 接口数，不是盘数 |
| USB SSD Preflight | 匹配磁盘的文件系统、RO/RW、Q=`max_sectors_kb`、N=`nr_requests`；缺项或不匹配时显示原因 |

每次独立读取两遍，角色在每遍首尾核对，快照不一致则清空并提示 `Changed; rescan`。
这只能发现采样时可见的变化，不能排除中间拔插后恢复同值。总线最多 512 项，
用 sysfs 的接口和父设备目录 inode 对照块设备祖先，避免把其他设备的 MSC 接口算给此盘。
总线为全局视图，不证明外设在哪个物理口。仅根 hub、无存储接口、驱动或速率未知、
子树挂载、队列属性无效均不能通过对应检查。Q/N 只读，不调整队列，不代表吞吐量。
例如 `ext4 RW Q1024K N128` 仅描述存储层，Record 仍阻断；未检查可用空间、写权限、
持续写速、原厂媒体目标或实际录制回放。A7M4 Method 19 仅参考读数格式和队列属性；
FX30 的完整 PORT1 文本、sysfs 拓扑和读数仍待实测，未知格式不按 0 处理。

采样前后核对 `soc:fusb_otg` 的 USB_HOST 和 USB 两个字段，缺字段、重复、冲突、
读错或角色变化拒绝确认。仅识别 USB 总线下 `sd[a-z]+`，以整盘及其直接分区的
major:minor 对照本进程 mountinfo，合并块设备、挂载和超级块只读标志。多盘、
多挂载、属性缺失（必需项）、超限或解析失败不选目标。最多 32 个分区，
不推断 FUSE/device-mapper 映射，不打开设备或挂载点，不挂载、测速或修改媒体层。

## 独立 Host LAB（默认关闭）

仅额外编译定义 `PILOT_USBSSD_HOST_LAB=1` 时在前四行与新增三行之间保留两个接口（索引 4、5）：

- `USB SSD Host Mode`：仅通过 Pilot file API 保存并读回 `usbssd.bin` v1
  （32 字节，magic 0x55534253、version、enabled、host_arg、reserved[4]，均 uint32）。
  保留 reserved，未知版本、非 0/1 偏好或未验证的非零 host_arg 不覆盖、不执行。
- `USB SSD Apply LAB`：显式单次异步请求原厂 StartHost(0)/StopHost，禁止自动重试、
  StopGadget、内核切换或强制接管。要求角色稳定、无 USB 盘、总线无外设，启动仅限 Off，
  释放仅限本实例启动且读回 Host 的情形。进程内记账不能证明跨休眠或外部切换的连续所有权，
  不用于这些场景。旧配置不会在启动时触发控制。旧版自动抢占逻辑不启用。
- 完成后重新读 Status：原厂非零 rc 原样报告（实机曾为 -5）；-1/-2 也可能表示库/实例
  不可用；-1001 配置、-1002 角色/所有权、-1003 总线或磁盘不空闲/未知、-1004 读回不符。
  拒绝或读回异常时停止，不尝试其他切换途径。模块不提供弹出或安全卸载。

`../tests/test_usbssd.c` 使用临时 sysfs/proc、模拟 file API 和 FSM；同一 fixture
分别编译默认与 `-DPILOT_USBSSD_HOST_LAB=1`。不连接相机。实机仍需核实完整 extcon
输出、USB 设备拓扑、分区和挂载视图、热插拔与恢复、原厂媒体目标及实际录制回放。

## Status: host mode ACHIEVED on real hardware (2026-12-29)

`echo drd_flip > /proc/udm/fusb` flips the DWC3 port from gadget to host
live on the FX30 — the exact mechanism the A7M4 daemon uses. Kernel dmesg
on device:

```
==>dwc3_drd_notifier(), event = 1
dwc3 f10c0000.usb: device exit        <- gadget torn down
dwc3 f10c0000.usb: host init          <- host started
xhci-hcd xhci-hcd.0.auto: new USB bus registered, assigned bus number 1
xhci-hcd xhci-hcd.0.auto: new USB bus registered, assigned bus number 2
Host supports USB 3.1 Enhanced SuperSpeed   <- controller capability only
```

Post-flip state: `extcon drd=1(host=1)`, `extcon0 state = USB_HOST=1`,
`/sys/bus/usb/devices/` shows usb1/usb2 root hubs, VBUS sourcing on
`USB_OTG_VBUS_PORT1`. Flipping again with `drd_flip` restores gadget.

## Forensics: why `UsbIfWrapper::StartHost` fails (rc=-5)

The earlier stage-1 design called `UsbIfWrapper::StartHost(0)` from
`libUsbControl.so`. On device it returns **-5 every time** (and
`StopGadget` likewise). Root cause, confirmed by disassembly:

- `StartHost` -> `doSyncStartStop` -> ObjMsg to the `UsbControl` FSM queue
  in **im.elf** (pilot modules are dlopen'd into pid 519, same process —
  the FSM object at `libUsbControl.so+0x30a70` is the live one).
- The FSM guards (`guardStartHost`, `guardHostRsrcNeed/NoNeed`) are
  trivially permissive; the -5 comes from the host-start action chain,
  which is designed for **USB-ethernet/tethering** (`libNetServiceEther`/
  `libNetServiceTethering` `UsbPort` FSM: `Idle -> WaitStartCmp ->
  StartedUsbHost -> ConnectedUsbEtherDevice`).
- `libInfraUsbCmn.so` contains the full host stack (`CUsbSvc::
  createHost/start_host/registerHost`, `CUsbHostStorage`,
  `usbif_register_host`) — but `usbif_register_host` has **zero callers
  in retail firmware**. Host mode exists only as a **factory testmode**,
  gated by `CUsbSvc::check_start_host_testmode_cid` reading Backup
  `0xe70006` (CID high byte `0x02` => testmode on), which then calls
  `registerHost` + `CUsbHostTestMode::LoadModules` (insmods
  `/usr/kmod/{usbcore,xhci-hcd,usb_current,scsi_mod,scsi_wait_scan,
  cdrom,sr_mod,sd_mod,usb-storage}.ko`).

This is historical evidence, not a supported switching procedure.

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
| `ioctl(/dev/usb/buspwr, 0xf20d, 2)` DRP_HOST / `1` SINK | `/dev/usb/buspwr` present; `usb_buspwr.ko` loaded — ioctl nr unverified |
| `echo drd_flip > /proc/udm/fusb` | **works** (host mode confirmed) |
| `echo typec_flip > /proc/udm/fusb` | file present; orientation handling unverified |
| `/proc/udm/usb_portMonitor` `3`/`4` (CC1/CC2) | present, same command set |
| `power/control=on` parent+child DWC3 | paths identical |
| `/dev/sda` via usb-storage | `usb_storage.ko` loaded; awaiting SSD test |
| UASP (`uas`) | **no `uas.ko` in `/usr/kmod/`** — BOT only unless module built |
