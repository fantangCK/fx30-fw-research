# FX30 USB-C 外录（USB SSD）移植状态

**2026-12-29 集成候选（未部署）：** 正常版 7 行，LAB 9 行。末尾增加供电状态、总线枚举、外录预检。`PORT1=?` 表示无法确认，0/1 是系统报告，不是实测电压。Root/Dev/MSC 分别统计根集线器、外设、存储接口。挂载后 Q/N 是队列参数，不是写速。只读双采样不一致时重新扫描。没有已验证的录制目标，Record 保持 Blocked；本轮没有切角色、挂载、写盘或替换媒体。后续先对照空口和接盘两次读数，再决定排查供电、枚举还是挂载。

参考实现：`reference/sony-a7m4-custom-firmware` Method 19（A7M4 已实机验收）。
目标：FX30 6.01，pilot 模块线（不动 ramfx/）。

**2026-12-29 历史卡包 `38BB8E765C3A7F7A`：只读诊断，未实现外录。** 真机日志确认 USB SSD 注册 4 项，用户读到从设备、No USB disk、未见、未见。用户确认 SanDisk E61 双 Type-C 直连，指示灯不亮；实际供电未知。四行来自同一次采样，不能据此判断盘或线损坏。按任一项重新采样，不自动切 Host。见[当前模块说明](../modules/usbssd/README.md)。

下方手工 Host 和双 root hub 是此前独立实验，不代表本卡包主动切换了角色，亦非 SSD 枚举或录像证据。

## 兼容性矩阵（真机已核实）

| 层 | A7M4 | FX30 6.01 | 结论 |
|---|---|---|---|
| 内核 | 4.9.337-scel | **4.9.337-scel+**（同版本） | ✅ 同代内核 |
| USB 控制器 | DWC3 `f10c0000.usb` | 同 | ✅ 一致 |
| Type-C/OTG | beets + `/proc/udm/*` 直写 | `usb_beets.ko`/`usb_portMonitor.ko`/`usb_buspwr.ko`/`usb_current.ko` **均已加载**，`/proc/udm/{fusb,usb_portMonitor,...}` 存在且可写 | ✅ **与 A7M4 完全同构**，udm 路径实测可用 |
| Host 仲裁 | daemon 直写 fusb/beets/portMonitor | `libUsbControl` `UsbIfWrapper::StartHost` **实测 rc=-5 被拒**；retail 无 host user（`usbif_register_host` 零调用方），host 仅 factory testmode（Backup `0xe70006` CID 门控） | ❌ FSM 路线证伪；**采用 A7M4 原始 udm 写路径** |
| 内核 host 栈 | daemon 需自载模块 | `xhci_hcd`/`xhci_plat_hcd`/`usb_storage`/`sd_mod`/`scsi_mod`/`usb_current` **开机已加载**（`/proc/modules` 实测） | ✅ 无需 insmod |
| UAS | 自建 `uas.ko`（去 RTL9210B 黑名单） | kmod 列表**无 uas.ko**；usb-storage BOT 已加载可用 | Stage 2+ 事项 |
| 媒体层 | libInfraMediaCommon/Detect .so 补丁 + 虚拟卡槽接管 | 两库均存在且导出全部 `mcmn_drv_*`/`InfraMediaDetectThread*` 符号 | Stage 2 事项，见下 |

## Stage 1 突破证据（真机 dmesg）

```
==>dwc3_drd_notifier(), event = 1
dwc3 f10c0000.usb: device exit        <- gadget 拆除
dwc3 f10c0000.usb: host init          <- host 启动
xhci-hcd xhci-hcd.0.auto: new USB bus registered, assigned bus number 1
xhci-hcd xhci-hcd.0.auto: new USB bus registered, assigned bus number 2
Host supports USB 3.1 Enhanced SuperSpeed   <- 10Gbps
```

翻转后状态：`/proc/udm/fusb` → `extcon drd=1(host=1)`；
`/sys/class/extcon/extcon0/state` → `USB_HOST=1`；
`/sys/bus/usb/devices/` → usb1/usb2 root hub；VBUS `PORT1=1` 输出。
再写一次 `drd_flip` 即回 gadget。sysfs power/control 路径与 A7M4
逐字一致：`/sys/devices/platform/soc/f1080000.usbs/{,f10c0000.usb/}power/control`。

## `StartHost rc=-5` 根因（已反汇编定位）

- `UsbIfWrapper::StartHost(0)` → `doSyncStartStop` → ObjMsg 发给 im.elf
  内 `UsbControl` FSM（pilot 模块即 dlopen 进 pid 519，同一进程，
  FSM 全局对象 `libUsbControl.so+0x30a70` 是活的那份）。
- FSM guard 函数全部恒真放行；-5 来自 host-start action 链——该链是为
  **USB-以太网/tethering** 设计的（`libNetServiceEther/Tethering` 的
  `UsbPort` FSM），retail 固件没有任何注册的 host user。
- `libInfraUsbCmn.so` 内 `CUsbSvc::{createHost,start_host,registerHost}`、
  `CUsbHostStorage`、`usbif_register_host` 全套存在，但
  `usbif_register_host` **全固件零调用**；唯一启动路径是
  `check_start_host_testmode_cid` 读 Backup `0xe70006`（CID 高字节
  `0x02`）→ `registerHost` + `CUsbHostTestMode::LoadModules`。
- 结论：stock 仲裁路径在 retail 休眠，内核直写路径才是正解——
  与 A7M4 项目结论一致。

## 模块完成情况（`pilot/modules/usbssd/`）

| 组件 | 状态 | 说明 |
|---|---|---|
| `pilot_usbssd.c` 骨架 | ✅ | 状态机、`usbssd.bin` 持久化、4Hz 监督线程、菜单注册 |
| `usbssd_storage.inc` | ✅ | `/dev/sd*` vendor/model/sectors/驱动/mount 只读探测 |
| `usbssd_menu.inc` | ✅ | Host Mode(BOOL)+Status+Disk+Restart 四项 |
| `usbssd_usb.inc` host 拉起 | ❌ **待重写** | 现走 `UsbIfWrapper::StartHost`（已证伪 -5）；需改为 `drd_flip`/`buspwr ioctl 0xf20d`/`power/control`/`typec_flip`/`usb_portMonitor` 序列 |
| host fixture 测试 | ✅ | `tests/test_usbssd.c` PASS（run.sh 已含） |
| 交叉编译 | ✅ | aarch64、GLIBC≤2.17、无 TEXTREL、17.6KB |
| 真机加载 | ✅ | 15 模块包已部署，`index=15/15 status=0` |

### 待重写的 host 拉起序列（A7M4 `usb_ssd_daemon.c` 移植）

1. `ioctl(/dev/usb/buspwr, 0xf20d, 2)` 请求 DRP host（`1`=sink 回退）
2. `power/control=on`：先 `f1080000.usbs` 父，再 `f10c0000.usb` 子
3. `extcon drd!=1` 时 `echo drd_flip > /proc/udm/fusb`
4. 方向：读 `extcon typec orientation`，需要时 `usb_portMonitor` 选
   CC1/CC2 + `typec_flip`（影响 SuperSpeed 通道）
5. 轮询 `/sys/bus/usb/devices/` + `/dev/sd*`，sysfs `speed`/`max_speed`
6. 关闭：`drd_flip` 回 device + `power/control=auto` 还原

## 明确未做 / 下一阶段

1. **模块 host 路径重写**（当前最高优先级）：以上序列落到
   `usbssd_usb.inc`，保留现有 extcon/disk 探测与看门狗结构。
2. **SSD 枚举实测**：插 SSD → `/dev/sda` 出现、速率读数、热插拔。
3. **媒体代理层（核心外录能力）**：A7M4 给 `libInfraMediaCommon.so`
   （mcmn_drv_rm_mount/open/reject 钩子）与 `libInfraMediaDetect.so`
   （ThreadInit/CyclicHander/ParseInternalMessage 钩子）打 PIC 补丁，
   把 USB SSD 虚拟成卡槽。FX30 两库符号齐全：
   - MediaDetect：`ThreadInit`@0xe8f4、`Update`@0xfb48、
     `CyclicHander`@0xc3f0（weak 4 字节 ret stub，可整函数替换）、
     `ParseInternalMessage`@0x1091c；对象偏移 +0x70/+0x74/+0x78/+0xa8
     与 A7M4 一致，vtable+0x50=CyclicHander。
   - MediaCommon：`mcmn_drv_rm_mount`@0x3be00、`rm_open`@0x3ba2c、
     `rm_reject`@0x3bcc4、`default_updatepginfo_write`@0x23624；
     devctrl 函数指针字段（+0x6c4..+0x7f0）、pgMode+0x67c、mutex+0x188、
     rootdevctrl+0x78 **尚未逐项核实**——rm_mount 已确认结构相似
     （0x1b8 步长全局表 @0x72590）但字段偏移需继续取证。
   - FX30 集成候选：模块内 `dl_iterate_phdr` 找库基址 + `mprotect` 打
     分支（hook 载荷是普通 C，可直接用 libc），替代 A7M4 磁盘补 .so。
4. **uas.ko**：内核同为 4.9.337-scel+，可尝试加载 A7M4 构建的 uas.ko
   （vermagic 需核对）；否则 BOT（usb-storage 已在）。
5. **录制联动/热插拔/休眠**：A7M4 daemon 的 recording_busy、
   suspend/resume、appFw 电源钩子在 FX30 无对应物，需重新取证。
6. **Open Gate / 5.7K 等高码率制式**：依赖第 3 项完成后实机验收。

## 真机验收清单

- [x] `PILOT_USBSSD_LAB=1` 构建包，modules.json 含 pilot_usbssd.so
- [x] 模块加载 status=0（15/15），menu 4 项注册
- [x] `drd_flip` → host 模式、xhci 双 bus、USB 3.1 Gen2（手工验证）
- [ ] 插 USB-C SSD → `/dev/sda` 出现（型号/容量/驱动 usb-storage）
- [ ] 模块开关驱动同一序列（重写后）
- [ ] 关闭 → `drd_flip` 回 device，SSD 安全卸载
- [ ] 拔 SSD → 状态回落，无 kernel oops
- [ ] 录制测试：SSD 能否成为录制目标（stage-2 gate）
- [ ] 休眠唤醒后状态一致

## 红线

- Host Mode 独占 USB-C 口：开启期间 USB gadget 功能（PTP/USB
  streaming/手机遥控）不可用；pilot SDB 走 WiFi 不受影响。菜单需提示。
- `drd_flip`/`typec_flip`/`usb_portMonitor`/`power/control`/`buspwr
  ioctl 均为可逆写，禁止扩展到 Backup/PDT/媒体结构盲写。
- 媒体层 hook 未完成偏移取证前禁止上线——错误偏移 = 变砖风险。
- 恢复路径必须始终可用：任何状态下 `drd_flip` 可回 gadget。
