# FX30 6.01：USB-LAN、端口供电与存储 Host 的静态证据（2026-12-29）

**结论：FX30 有独立的端口策略请求和 Host 存储注册/注销路径。尚不能把任一请求解释为已对外供电，也不能证明安全恢复。** 旧文中“`usbif_register_host` 零调用方、仅工厂模式”与原厂 ELF 不符。历史 `StartHost(0)=-5` 仍是有效的失败观察，原因不唯一。此文只记录取证，不提供操作流程。

## 样本与边界

- WSL `/root/fx30/fx30-qemu/runtime/analysis/native-assets.json`：`model=0x11030082`、`version=6.01`，包 SHA-256 `33f287f322990b20796cafcd968d130fac04228f5b620b823f407b09a02428f9`（与 `qemu/output/import6.log:5`、`docs/5-qemu.md:71` 相符）。`removed_modules` 明列 `usb_buspwr`、`usb_beets`、`usb_portMonitor`、`usb_current` 等；实际 `menu-root/usr/kmod` 缺这些文件，不能据此判断原机缺驱动。清单也列出移除 `libUsbBusPower.so`，但当前目录和 `ui-originals` 均有同哈希副本，不据此推断 QEMU 加载状态。
- 驱动来自本地解包树 `qemu/output/dbg15/kmod/`，vermagic `4.9.337-scel+ SMP preempt mod_unload aarch64`。同树 `lib/libIMDB.so` SHA-256 `dd425502b7b2eec5352f94350aec40b7a8da78d618839f933cdef473907c2daa` 等于导入清单原始值，以下五个库与 `menu-root/usr/lib/` 逐一同哈希。当前模拟树的 libIMDB **不同**，故仅引用解包树原版。没有重新解包或与机上 ko 比对，不能将版本旁证说成逐文件真机验证。
- 使用 AArch64 `objdump -dC/-dr/-s`、`readelf -Wr/-sW`、`nm -DC`、`strings -tx`。下文 `.so` 为 ELF 虚拟地址、`.ko` 为 `.text` 节内偏移，均为十六进制，不是运行时地址。未执行目标二进制、设备控制或联机操作。

| 文件 | SHA-256 |
|---|---|
| libBusPower.so | `4c39d2789745a4638490da1aa41b39c90980c7dd30837a693e87085689bbcc0e` |
| libUsbBusPower.so | `c606880c92ecf6028c436233b50e0b08791ff8cf0d9dbae748359b38013f5748` |
| libUsbControl.so | `2bf51f28fd5066e56afc8bbb02ddbaa96b36f57ff2a823cecf9f901781754ed9` |
| libInfraUsbCmn.so | `ee813cf882deb556672482874d232444c0d6cfa8aa91f8d2b1aa4c317cdcbaf6` |
| libInfraUsbHostStorage.so | `58675a70aeed2d271badfd5f617fa3dcac8d5f2be407fb6b39a5d9c9e622781a` |
| usb_buspwr.ko | `65b289507af1e28faf51ea5cd927b9bd2f1f14dc0729923099dcb19ba1450b5a` |
| usb_beets.ko | `236f54096161e71a5ba2f657a96acb4fd7ab9d3a3c4ba5b4ff79085b2ec26ad6` |
| usb_portMonitor.ko | `47f3e3974a30ec54e3e424fbe42558c085326dfef6344e5d448d2a7d5a91910e` |

## 1. 供电策略：请求编号可证，DRP 命名及实际供电不可证

1. `libBusPower` 的 `preProcessCateBusPower+…`（50ec）调用 `SetUsbBusPowerSetPortRole`（6754）。仅 0/1 分支到 67b8–67c0：`CallInfraUsbBusPowerAPI` 参数号 10、长度 4。`libUsbBusPower::AnalyzeParams`（7bfc–7c1c）按编号减 5 查表，88ac+5 为 2b，`7c20+4*2b=7ccc`，解引用一个 int，7cd4 调 `SetPortRole`。
2. `OpenResourceFile`（5bec–5bf8）引用 88d7 `/dev/usb/buspwr`，保存 fd 至对象 +176（十进制）。`SetPortRole`（603c–60c8）从同一字段取 fd，**上层 0→标量 1，上层 1→标量 2**，6064–6068 可见 `0xf20d` 和 `ioctl@plt`。不是把上层枚举原样转发，也不是传结构指针。
3. `usb_buspwr.ko` 22dc–22f8 按请求号减 `f200`，2358–236c 查 `.rodata+48` 半字表。索引 13 的表项是 `ca`，`2370+4*ca=2698`。2698–26a8 检查低 32 位为 1 或 2，2740 的 CALL26 重定位为 `usb_buspw_ic_set_port_role`。**2744 直接跳到 26f4，2708 清零返回槽 w21，2344 返回该槽。** 非法值路径在记录错误后也落到 26f4。此分派层不传递底层协商结果；不能以返回 0 判定成功。
4. `usb_beets.ko` d70–da4 将参数交给 `usb_buspwric_SetPortRole`（56f0）。参数 2 的分支构造 `[1,0,0,0]`；参数 1 在 57c0–581c 检查两项默认值，均为 2 时构造 `[2,0,1,2]`，否则 `[0,0,0,0]`。默认值与 `GetDefaultPortRole`（5bb8）读取同一 `.bss+350` 对象的 +128/+132（十进制）；**不是保存此次操作前的现场**。3090–30b0 的 `GetSourceTestMode()==1` 分支也使用 `[2,0,1,2]`，不证明当前启用了该模式。
5. 574c–575c 在互斥区调用 29f0；2a1c、2a78、2ad4 依次提交命令 `0xb,0xc,0xb`，首尾参数字节为 0、1。`.rodata+488/4b0` 的描述项及 490/4b8 字符串重定位对应 `PORT_ENABLE`、`Change PD port parameters`。6640–6684 将四个字段各取低字节。**这是端口重新配置过程，并非无扰动状态查询**。请求参数与状态枚举是两套值，不能把命令 2 直接解作已协商 Source，也未从本机枚举名证明它必为 DRP。

## 2. 数据 Host：原厂存在非测试注册路径，不能等同于已获授权

- `libUsbControl`：`guardStartHost` 16530 返回 1；`guardStopHost` 16538–16574 检查 `(当前掩码 & ~请求掩码)==0`；`guardHostRsrcNeed/NoNeed` 16578/16580 分别返回 0/1。不是所有 guard 恒真。`actionIfStartHost` 15f84–15fa0 先处理功能掩码；15fa4–15fd0 在 Backup `0xca0002` 读到单字节 1 时调 `SetupVoltage`，15fdc 调 `StartHost(0)`。`actionIfStopHost` 160b4 调 `StopHost`，160d0–160ec 同条件调 `RecoveryVoltage`。15460/15468 只是把 0/1 交给 `sendFrontVmodify`，未证明是 Type-C 电源角色恢复。
- `StartHost/StopHost` 17f90/17fa8 使用 DID `0x64`，分别保存/复用参数；18a1c `doSyncStartStop` 可在动态 ID、同步操作或接收完成消息时返回结果。`doStart` 18998–189e8 和 `doStop` 18a04 为间接调用。不可把一次 `-5` 唯一定位到某个 guard 或缺驱动。
- **直接反证“零调用方”**：`libInfraUsbCmn` 17518–17560 的 `0x64` 路径经 GOT 32e60 取 `ptbl_host_did_to_fid`（34a38 → 1ce30，内容 `0,-1`），经 32af0 取 `ptbl_usbif_user_ops_host`（34cb8 → `usbhmscif_user_ops_dvd` 32388）。头两个重定位分别是 1bdf0、1bc98。前者在 1be9c 明确 `bl usbif_register_host@plt`（FID 0），17dc4 转 `CUsbSvc::registerHost`；`new_host` 113dc–113ec 对 FID 0 构造 `CUsbHostStorage`。后者 1bd00 调 `usbif_unregister_host`，1bd08 清两槽；16d68–16d8c 可见取表第二回调。另有独立 `check_start_host_testmode_cid` 1467c 注册点。表名 `dvd` 不证明支持 E61。
- **缺失前提候选**：1be40–1be74 检查全局上下文及两个槽。上下文空或任一槽已占用可返回 `-5`。`usbhmscif_init` 1bff8、1c0a0–1c0a8 可建立该上下文。`libInfraUsbHostStorage::HostStorage::PreInit` 38ec–38fc 调该函数，参数 1 和 `funcHostMscIfCb`（GOT 16fa0）；`Exit` 4a20–4a28 同接口传空回调。原始 libIMDB 有库名和 Init/Exit 字符串（文件偏移 bed8/bef2/bf06），不证明零售运行时已初始化。
- `libInfraUsbCmn` 17564–1756c 注册回调非零也可汇入 174b8 的 `-5`；17600–17618 的 `CUsbSvc::start` 多种非零结果也可映射为 `-5`。1374c–13780 入口状态不为 5 时返回 6；137f8–1380c 与 13844/13890 对 DID `0x64` 分发至 `start_host`，11668 提交 `CUsb::request`。**后续优先核查既有记录中的 PreInit、注册槽占用、服务状态及失败阶段，不能直接重试或绕过原厂仲裁。**

### 2.1 为什么只见 UsbCmn 不等于已经启动 HostStorage

- 原始 `libIMDB.so`：`IMDB_get_entries`（9e6c）返回 `imdb_raw + 0x100`，`IMDB_find_entry`（9e00）按步长 0x48 比较 +12 的 16 位 ID、+8 的目标掩码。`libInfraUsbCmn.so` 位于 1e930，ID 0xe7；`libInfraUsbHostStorage.so` 位于 207d8，ID **0xee**，+8 为 0x7fffffff。后者位于 20748 的 `0x08000009` 分界之后，与 MTP/MSC Server 同组。它们不是相同的启动阶段。
- `qemu/output/dbg15/bin/im.elf`（本地 SHA-256 `5171f576d8b76cfbf15581389183b390c445bd6ff9dd97fd6668c5f64e77dc91`）403138–40314c 以 `0x08000009` 为停止条件调用 4064fc；406570–40657c 在命中分界时退出，未到后续 0xee。按 ID 查找的 40639c 另有路径，不能据此推断该库不可加载。下节追到原厂 Hotplug 的按需请求。
- `UsbHostStorage_Init` 3734–3738 调 GetInstance、PreInit；3754–377c 将 0xee 填入线程描述并创建 `UsbHostStorage` 线程（名称 5118）。PreInit 38d8–38e0 注册 OSAL 消息队列回调，然后进入 `usbhmscif_init`。`libInfraUsbCmn.so` 的 `CUsbSvc::module_install`（13d04）和 `module_uninstall`（13d0c）都只返回 0，不负责装载此库。不能把 StartHost 当成加载器，也不应手调 Init 代替原厂生命周期。
- 真机 `usb_role_probe.py --services` 对照见 [USB 日志](../../docs/usb-ssd-fx30.md)。`libInfraUsbHostStorage.so` 文件存在，采样未见映射；历史 `-5` 与本轮不是同一次调用。加载问题与端口是否供电仍需分别验证。

### 2.2 Hotplug 是 0xee 的原厂请求方，端口策略和 Host 启动分步完成

静态样本为同一 `dbg15/lib`，SHA-256：`libObj.so` = `b8c1cd83c697bc849534f11cd96a898ce2fc72b4b16256de155c07b307a455c6`，`libNetServiceEther.so` = `203b084190a968c732d09fd45e304c406a32eb664d98626114dcf7f178675375`，`libInfraAdjMedia.so` = `f742f7d7691e8602a1845cc94afe9f2cac41fc3dbc40c71398a56a7a5416e7d1`。下列为控制流证据，不是可重放的调用约定。

1. `libObj` 的 `Hotplug_Init` 在 1bcd80–1bcdb4 以 1f3086 的 `Hotplug` 创建线程。1b7628–1b7644 构造同名 UFW 状态机；261ed8 → 2cdca8，表项 2cdcb8 → 260ed8，260ee8 重定位到 1b7d38。1bb304–1bb310、1bb43c–1bb440 关联 0x81002 和 `DefHotplug::MSGID_START_FUNC_CMD`；1b7130–1b7140 映射到事件 0。260e30 起有多个条件分支（包括资源获得标志、BusPower 返回字段），不是收到命令就必然启动。
2. 状态处理 1b7d38 经 1b786c 请求 IM 装载 ID 0xee；`im.elf` 402e4c–402e68 分派至 406374 并回填结果。1b7d88–1b7d90 同时检查通信和回复；失败不会继续请求角色。成功后 1b7e10 调 1b9868（BusPower 的 0x1007，参数 0x1017=1，`libBusPower` 508c–50ec 对应 `SetUsbBusPowerSetPortRole`），1b7e18 调 1bcba0（`RsrcAcsr::Acquire`，1bcc48 有阻塞等待）。不能在 Pilot 菜单同步调用，不能将角色请求返回当成供电确认。
3. 1b7e1c–1b7e58 从可选参数 0x1109 取功能索引，缺省为 0，经位掩码传到 1bc69c；此处构造 USB Control 的 0x85002（`libUsbControl` 14440–1444c、14748 → 194cf `MSGID_START_HOST_CMD`）并等待完成。与只调 `UsbIfWrapper::StartHost(0)` 不等价。失败分支 1b7e7c 请求卸载。表中另一处理 1b90a4 依次请求卸载、释放资源及端口策略 0（1b7930、1bccd8、1b974c）；未证明所有失败都能完整回退或恢复原始连接。
4. `libNetServiceEther::UsbPort::Idle::funcStartHostReq` 10f24–10f78 构造 Hotplug 启动请求，显式指定功能索引 **1**。`libInfraAdjMedia::AdjDevice::StartUsbHost` 1529c–152e4 使用同一消息，未见设置该参数。不能把网络功能当成存储功能，不调用调整工具。机上 SDB `--threads` 已见 `Hotplug` 和网络库，未见 `UsbHostStorage`，待用原厂菜单比对。未向机身发送任何 IM、Hotplug 或 BusPower 消息。

### 2.3 存储服务有磁盘分支，但不会自行启动 Host

- `libInfraUsbHostStorage.so::HostStorage::hostMscIfCb` 4574–45c0、45dc–461c 分别比较 7 字节 `/dev/sr`（5130）、`/dev/sd`（5128），对应设备类型 0x1000、0x1001。分别用索引 0 调 `MediaConfig_GetMediaId` 后传给 `SetStorageInfo`。437c–44c4 可见后者查询消息 0x1004，0x1001 走类别 2；返回状态、条目数量和媒体 ID 另有检查。**确认有磁盘处理代码，不表示已经挂载或可作为录像目标**；不能从 `usbhmscif_user_ops_dvd` 名称推断只支持光驱，也不能靠调用回调拉起 Host。
- `libInfraMediaConfig.so`（SHA-256 `483548d53dfbe941b6e66486d8d18ee3930bfd726fa524aa73a0ca6ac275c486`）`CreateMediaInfoTbl` 5e60、5ebc、5ee4–5f18 经 `CreateFuncInfoByBackup` 及媒体项检查决定入表。5934–5948、6714–6728、68f4–6908 将对象偏移 +40（十进制）标为 `funcUSBHost`。4698–46a4 是 `ChkSupportFunc` 读该字段的条件分支（配置项 +70 非零，且未走前面选项）。5738–5764 从 Backup `0x010d0085` 读一字节，读成功且等于 1 时置该字段。另一分支 5a20–5a78 检查 `0x0115005b`，**含 `SetBackupVal`/`SaveBackup`，绝不可将初始化函数当只读查询调用**。该字段是媒体表条件，不是外接时自动启用 Host 的开关。
- `libInfraUsbCmn.so` 1bbfc–1bc38 `GetNodeTimeOutValue` 默认 60，长度为 2 时读 Backup `0x00e70004`；1bc6c–1bc8c 乘 1000 交 `usb_timer_que`。未证明此前 USB-LAN 的 1.384 秒窗口是此定时器导致的。
- 仅对仓库私有历史样本 `dumps/Backup-wizard-complete.bin` 离线核对：对应报告为 2026-12-09，文件与报告 SHA-256 相符，两段 BK4 均通过自身校验。用 `tools/pdt_common.py` 的 `parse_props` **逐段**读取，0x010d0085 两段都是 1；第一段 0x0115005b 为 0、0x00e70004 为 60。不是本轮相机在线值，不推断媒体表一定包含该盘。不写 PDT，不改超时。下一次对照须分别看 Host 角色、HostStorage 线程、MSC、同祖先 sdX 非零容量和直接挂载，不能以常驻媒体库映射代替其中任何一级。

## 3. 哪些状态能区分 E61 的问题

| 证据 | 能说明什么 | 不能说明什么 |
|---|---|---|
| `soc:fusb_otg` 的 USB_HOST/USB、UDC 状态 | 数据侧 Host、Gadget 或未激活 | 电源方向、供电能力 |
| fusb `internal latch:` 和 `readouts:` 的 PORT1 | 两段一致才是稳定报告；已见从设备时两段均为 1 | 不是电压表，也不等于相机对外供电 |
| Beets 同次连接的 CC、Data Role、Power Role、Type | 可分别识别连接、UFP/DFP、Sink/Source、PD 或非 PD | 不保证日志自动出现；缓存和历史行不能代替本次连接或实测电流 |
| USB root hub → 非根设备 → MSC → 同祖先 sdX | 依次确认控制器、外设枚举、存储接口、块设备 | 仅 root hub 不能确认盘；后续仍需直接挂载与写入验收 |

`usb_beets.ko` 5910–5960 的 `GetPortStatus` 加锁复制 32 字节缓存。11e8–1208、14d0–14dc 区分连接、CC1/CC2 和断开；120c–123c、14e4–1530 对应数据字段 1=UFP、2=DFP，电源字段 1=Sink、2=Source。打印模板含 mV/mA，另有 `VBUS voltage` 模板；不将两者视为同一测量。`usb_portMonitor.ko` 帮助文本列有 CC1/CC2 选择，非被动读数。没有证明存在无副作用且可轮询的 Beets 即时读回接口。

**跨机型边界**：`reference/sony-a7m4-custom-firmware/native/usb-ssd-recording/usb_ssd_daemon.c:37–39,403–414,514–590,1436–1480,1712–1724` 是 A7M4 的角色命名和控制时序。其所谓 CC 查询在 576 有 proc **写入**，不属只读。仅以本机证据确认上述编号、分支和模板；不移植角色名、CC 极性、时序或回退保证。

**补充：原厂缓存与实机只读观察**。`libUsbBusPower.so` 的 `UsbBusPower::GetBusPowerPortStatus`（6df4）在信号量保护下复制 `this+0x88` 的 18 字节缓存，并非直接读取 CC。`GetInstance`（4fdc）可能创建对象，未调用。单独的 Wi-Fi SDB 观察（见 `pilot/docs/usb-ssd-fx30.md`）：同一次开机接 E61 与拔线后都为 `USB_HOST=0 USB=1`、UDC `not attached`、PORT1 两段均为 0。新工具 `pilot/tools/usb_role_probe.py` 只读汇总 Beets、vbus0、vbus1 中断次数，不读取事件队列。拔线后的稳定累计值是下一次对照的起点，不是 CC 电平或供电状态。

**E61 结论与恢复边界**：`pilot/docs/usb-ssd-fx30.md` 开头的用户直连不亮、另一包 Gadget/PORT1=1、历史手工 Host 双根 hub 是三组不同记录，不可拼成同一次协商。没有本次 E61 的同期 Source/DFP 与非根枚举证据。历史 DRD 翻转回 Gadget 不是任意前态的逆操作；StopHost、注销、前端电压恢复、Beets 默认策略和重新枚举各自独立，未证明自动恢复原连接、热插拔、休眠或 WBI 安全。保持控制与外录阻断。

## 4. 原厂 USB-LAN 启停与供电管理（2026-12-29，离线复核）

**原厂把网络会话、端口电源策略、控制器运行时电源管理和数据角色分开管理。** 网络连接失败并不等价于 VBUS 异常，数据 Host 启动也不是对外供电完成回执。下文只说明原厂行为，不是可调用 ABI 或复现实机操作的步骤。

补充样本：`qemu/output/dbg15/lib/appFw.so` SHA-256 `72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883`；WSL `runtime/analysis/menu-root/system/vmlinux.bin` SHA-256 `6c47049aff99bac2fcab2f43566a5ea26321b153d7e123bdc414e43a773d184c`，内含 `4.9.337-scel+`。内核地址为该文件内偏移，用导出符号地址与字符串指针对照；没有比对运行中内核。其余样本见第 1、2 节。下列地址、消息号及带 `0x` 的偏移按十六进制。

### 4.1 谁发起、谁释放

- `appFw` 的 `sequence_start_usb_host::run`（2db255c）按字段 `+0x1bc` 分派，值 0 分支先注册通知（2db2644 → 2ddd384 → 2e82ac8），再启动 Ethernet Host（2db2650 → 2ddd344 → 2e82a1c）。对应 `sequence_stop_usb_host::run`（2dc98d8）值 0 分支先停（2dc99d0 → 2ddd3c4 → 2e82b88），再注销（2dc99dc → 2ddd404 → 2e82c34）。启动、停止包装各有 `USB Force mode. do nothing.` 分支；普通分支分别构造 `0x5001/0x5002`，发送后等应答。另有资源申请和释放序列（2b56b88、2d59c64），两边使用同一标识 `0x1e4`，不是 Host 启停本身。
- `libObj` 的 ObjNetSetting 也有构造网络侧 `0x5001/0x5002` 的路径（1a08b4、1a091c）。**两处是分别观察到的入口，尚未证明每次 appFw 请求都串行经过 ObjNetSetting。** `libNetServiceEther` db20–db2c、db70–db80 将网络请求映射为 `0x301/0x302`。Idle 的启动路径向 Hotplug 提交功能索引 1（第 2.2 节），10644 的 `WaitStartCmp` 处理完成结果。启动完成和 USB 网卡识别成功是不同事件。
- Hotplug：`libObj` 表指针 2cdca8 起，初始表 260e00。事件 0 的三条记录（260e30、260e48、260e60）依次为 **资源标志未置 → 状态 3；BusPower 查询结果为 2 → 状态 2；无条件 → 状态 2**。前者 1b9454 读对象 +332（十进制），1bbac8–1bbafc、1bbc30–1bbc50 对 `0xa2000/0xa2003` 置位/清零。状态 3 表 261028 的入口 1b7a10 走完成回复，不是状态 2 表 260ed8 的启动处理 1b7d38。**不能把查询值 2 当成启动必要条件**；互补判断 1b9428 也不能据其存在推断本表使用了它。
- 状态 2 入口按第 2.2 节请求装载 HostStorage、请求端口策略、申请资源、向 UsbControl 提交功能掩码。1b9868–1b994c 校验通信、回复及结果，但失败记录后共用返回；1b7e10 之后直接进入资源申请，未见以 PD 协商完成为条件。1bcc48 的资源等待及 `libUsbControl` 18a68–18a74 的完成等待均可传入 `-1`，不应在菜单线程同步复刻。没有证据表明此前卡死停在这两处。
- `libUsbControl` 15f84–15ff0：请求掩码与活动掩码重叠时走结果 6；不重叠则先合并，已有其他功能时跳过底层启动，仅首个功能进入条件 `SetupVoltage` 和 `StartHost`。`guardStopHost` 16538–16574 要求停止掩码覆盖活动位。**不能拿 LAN 的索引或活动位当作独立 SSD 会话。**

### 4.2 供电、runtime PM 与 OTG 不是一个开关

| 层 | 原厂证据 | 不可推断 |
|---|---|---|
| Type-C 端口策略 | Hotplug 1b98a0–1b98b8 请求策略 1，退出 1b9784–1b979c 请求策略 0；BusPower → UsbBusPower → buspwr → Beets 见第 1 节 | 恢复默认策略不等于恢复接入前的协商结果，受理不等于输出稳定 |
| 状态回报 | `libUsbBusPower` 781c–7894 比较更新前后缓存并检查 `IsVbusReady`；6b64 检查两组有效位和状态。7954–79bc 另判断 Sink、配置和充电器。70a8、7018 分别做状态转换和带充电器标志的上报 | `IsSinkReady` 不是对 SSD 的 Source 就绪判据 |
| 上层状态 | `libBusPower` 62f4 的类型 2 回调将 0/1/2 转为 1/0/2，保存至 +312（十进制），503c–5054 回填 `0x100e`。`libObj` 1b9984–1b9aa8 读取，通信/字段异常也可经 1b99d0 → 1b9a7c 返回 0 | 此字段的 2 与 Beets 电源角色 2 属不同枚举；0 也不一定是有效测量 |
| 控制器 runtime PM | `libInfraUsbCmn` 11608–11668 提交请求；`createHost` 14034–140a4 尝试向 `f1080000.usbs/f10c0000.usb/power/control` 写 `on`，打开失败走错误分支，写后未见读回；成功路径继续模块、定时器、线程、事件（14288）和 Host 对象（142c4）。`mes_stopHost` 10d14、10d78–10e5c 有删除 Host、撤销计时和写 `auto` 的路径 | 这里观察到的是子设备 PM 策略，不是父子节点均已激活，更不是 VBUS 电压 |
| 其他设备节点 | `libUsbControl` 18a94–18aa4、18b00–18b10 的 Host DID `0x64` **跳过** 186c4 的 `/dev/usb/portmon` 操作；`libInfraUsbCmn` 143d0–14470、14550–145a4 的 `/dev/usb/cur` 受 +408（十进制）的测试模式相关值限制，参照 13ffc | 不能把 portmon、测试电流控制或前端 `SetupVoltage` 当成 USB-LAN 无条件供电步骤 |

### 4.3 从原厂服务追到内核：为什么直接翻转不等价

1. `libInfraUsbCmn` 13274–13284 对应 `/dev/usb/otgcore`。`createHost` 14304–14348 根据状态和速率提交速度及 Host 请求。内核 2e4c60–2e4c7c 对 Host 请求 `0xe306` 分派至 2e5318：先查模式为 2，再依次通过 `+0xa8` 设置端口类型、`+0xa0` 设置 PHY、`+0x48` 启动 Host；各阶段有独立错误出口（2e5454、2e582c、2e57ec、2e57d0），成功后才通知注册驱动（2e53b8–2e53f4）。
2. 内核初始化 5cc884–5cc8c4 绑定 FUSB 操作表 `637748+0x28=637770`。`+0x68` 取模式（2d1b10），`+0xa8/+0xa0` 指向 2d1f90/2d1820，`+0x48/+0x50` 指向 2d2348/2d20e8。启动分支检查 idle（2），经 2d3f30 更新 extcon 并同步，再检查寄存器读取条件并轮询 bit 0（2d2388–2d23b4），成功打印 `host started (lc=%u)`，把模式置 5。**`lc` 是循环计数，不是电流、功率或毫秒。** 2d23f8、2d244c 分别有超时和寄存器未准备的错误出口。
3. `libInfraUsbCmn::stop_host` 116a0–116e8 先发通用停止请求 `0xe304`，再处理 Host 功能和清理。内核 2e4ee4 → 2e5200 → 2e3c78，跳表 `46f67c[5-1]` 指向 2e3d40，取 `+0x50` 调用。2d20e8 检查模式 5，改回 2，读取 DRD，提交 extcon 0，按原状态执行回调，成功路径有 `fusb_try_stop_host gadget started`。该行证明到达停止分支，不证明谁发起、PD 已恢复或 Gadget 已与电脑完成配置。
4. 对比历史 `drd_flip`：内核 2d2820–2d2830 → 2d28c0 → 2d4030，仅取 extcon 状态、取反后进入公共 2d3f30。导出表核对 `extcon_get_state/set_state/sync` 分别为 311120、3121a0、311468。**两条路径只在角色通知层汇合**；直接翻转没有上述 OTG 模式检查、PHY 准备和 Host 就绪轮询，也未走上层资源与供电策略。不能以双 root hub 证明原厂会话已经建立，禁止用重复翻转做恢复实验。

### 4.4 网卡识别失败能追到哪里

`libNetServiceEther` 初始化 9d64–9d84 从 157b8、157c0 复制两条小端记录。fd24–fe18 取 Hotplug 16 位字段 `0x110d/0x110e`，分别与下表比较；`libObj` 1ba104–1ba140 可交叉检查字段来源。

| 条目 | VID:PID |
|---|---|
| `0x3002` | `0b95:1790` |
| `0x3003` | `0bda:8153` |

`StartedUsbHost::funcConnectDevice` 108fc–109ac：匹配走网络配置等待。缺字段或无匹配描述时发 `0x5203`，发送成功后进入 `ConnectedUnsupportDevice`（10990、1095c、fba8）。这是网络功能的识别表，不是内核 MSC 白名单。没有该次 SSD 的完整 VID/PID 或网络事件实录。

- **直接通知路径**：`appFw` 2e82b60–2e82b78 注册 `notify_event_callback_ether_host`（2e81318）。2e8137c–2e813f4 将 `0x5201/0x5203` 转为 `0x0a/0x0b`，经 2a7865c 排队。名称表 416e400/416e410 对应 `INFRA_NOTIFY_USB_ETHER_CONNECT_SUCCESS/FAILED`。消费者 2a7a3d4–2a7a3f4 按 `3800f90` 跳表分派到 2a7b8fc/2a7b940，分别投递 `0x30019/0x3001a`（2737e44），名称表 41758b0/41758c0 为 `MODEL_USB_ETHER_CONNECTION_CONNECT_SUCCESS/FAIL`。**失败已经追到模型事件，尚未闭合从该事件到停止序列的条件。**
- **ObjNetSetting 路径**：`libObj` 1b4a38–1b4af0 将 `0x5201/5203/5202/5204` 映射为 `0x8800/8801/8802/8803`。表 2c3380 的 `0x8801` → 1a070c，构造类别 `0x3a54` 的 `0x5001` 并经 19e98c 向上通知。此处 `0x5001` 与网络启动请求不是同一通道。已证实的停止入口是显式 `0x4002`（2c3300 → 1a0a2c）或支持设备断开 `0x8802`（2c3390 → 1a0ac4）的 Ethernet 分支，分别在 1a0aa4、1a0b30 进入 1a091c。没有证实 `0x8801` 必然触发 `0x4002`。
- **停止与异常分开看**：不支持设备状态能接收显式停止请求（`libNetServiceEther` 115b8、1163c）。`libObj` 260f20 → 1b85bc 清除对应功能位，非零索引经 1b7a1c → 1bc894 发送 `0x85003`。状态退出项 260ef0 → 1b90a4 请求卸载、释放资源和恢复端口策略。另一条 `libUsbControl` 184a4 的 `0xa6001` 在 `libObj` 1bb768 对应 `VBUS_ERROR_EVT`，1bbbd8–1bbbf8 转成 `0xa3001` 的 `OVER_CURRENT_DETECTED_EVT` 并广播。**存在保护通道不等于当时发生过流**，也未证明所有异常都能完整恢复。

### 4.5 与实机短亮窗口核对

历史 `usb-lan-blink-1798532654.txt` 的 5 段 `host init → host exit` 分别持续 0.457、17.321、0.428、0.165、1.384 秒。只有末段捕获非根存储设备。1838.751395 的 `fusb_try_start_host host started (lc=22)` 和 1840.387413 的 `fusb_try_stop_host gadget started` 与上述两条内核路径相符。1840.131998 已 `host exit`，1840.167151 才报容量失败。此轮设备为 Fanxiang PS1008，不能用于证明 SanDisk E61 身份或诊断后一次卡死。完整时间线见[实机记录](../../docs/usb-ssd-fx30.md)。

| 原厂计时器 | Backup 项 | 默认值 / 历史样本（秒） | `libInfraUsbCmn` |
|---|---|---|---|
| 等待 pullup | `0x00e70005` | 20 / 20 | 144d4–14534、11cc8 |
| 枚举 | `0x00e70030` | 60 / 60 | 14c24–14c6c、11d18；14ca0–14cec 处理 pullup 后切换计时 |
| HostStorage 节点 | `0x00e70004` | 60 / 60 | 1bbfc、1bc6c–1bc8c |

历史值取自第 2.3 节的模拟环境备份，第一段 `0xca0002=0`，不是当前机身读回。三个默认时长都不符合最后一段 1.384 秒窗口，不能排除其他计时器、错误或上层取消。不改 Backup/PDT，不延长超时。

**下一项取证**：分别追 `0x3001a` 的模型消费者与 Hotplug 异常广播。在能拿到同次会话的上层日志前，不把网络失败、供电异常或容量错误指定为退出原因。独立存储会话必须有自己的资源归属和成对释放；不得屏蔽保护、伪装网卡或强留 LAN 会话。

## 5. 从 Host 到可读卷：逐级验收（2026-12-29）

**修正 §2.2 第 3 点**：缺少参数和显式提供索引 0 都能生成掩码 1，但 `libObj 1b7e1c–1b7e58` 前一种会跳过槽激活。USB-LAN 使用功能 1；`libNetServiceTethering.so`（哈希见[Hotplug 复核](hotplug-evidence.md)）`NstMessage::SendUsbHostRequestToHotplug 10a08` 的 `10a30/10a3c/10a50` 也对应类别 `0x6101`、值 1、字段 `0x1109`；`14950–14958` 为启动，`13b5c/13d0c/14098/14c74` 有停止请求。不能拿网络会话代替存储会话。

1. **Host 与存储识别**：启动广播 `0xa3000:0x1002=1` 不是绑定后的 `STAT_RECOG_OK=5`。设备信息和 PowerContract 状态有各自来源，二者可先后到达。绑定/解绑及释放位须分别核验。`0x3001a` 的失败屏幕 `0x1b4` 有条件停止路径；没有同次事件证据，不能据此断言是短亮原因。调整工具的 `Async_RfTest` 涉及写 Backup，不能拿它试机。见[热插拔、绑定、退出与调用方](hotplug-evidence.md)。
2. **整盘与媒体配置**：`0x1001` 是存储类别，不是媒体 ID。历史 BK4 中唯一 USBDEVICE 记录为 `media=0x2000 / device=0xd600 / /dev/sda`，16、17、32 均置位；`INIT` 和 `SLOT_SSD` 未置位。另一份原厂种子中 `EXISTMEDIADRIVER` 两段均为 1，普通初始化成功才会选真实 SCSI 表。不能外推为本轮 PID 的变量值，亦无依据去改这些属性。见[配置与两层挂载](media-mount-evidence.md)、[SCSI 与 dummy 分支](mcmn-evidence.md)。
3. **卷**：`MediaMount 0x41000` 需要检查错误字段；驱动成功也不能替代 `Fsys_Mount` 返回及盘符。`libInfraFsys.so` 的 `PrFILE_Mount 3d964 → pf2_mount 54c74 → PFVOL_mount 852e0` 下游在 `83af8/83b7c/8384c/83938` 进入驱动挂载，`56dbc` 有 `PFDRV_EXFAT_GetBSSInformation`，`86c3c/86d10` 有引导区检查。Linux 未注册 exfat 不能否定此路径，反之 PrFILE 盘符也不是 POSIX 目录 fd。核对[盘符与容量](fsys-drive-evidence.md)和[离线双快照校验](../../tools/usb_fsys_volume.md)。
4. **不可覆盖与所有权**：`Fsys_Open 3170c → 31810 → 2c084`，`2c2ec` 检查 `0x1c` 掩码。Create 位 4 在 `2c460 PrFILE_create` 返回 `0x80000022` 时可转 `2c48c fopen`；`0xE` 包含截断，另见 `2c3e0/2c55c` 的截断路径。不能将 Pilot 原有文件 API 当作 `O_EXCL`。同盘存在原厂打开句柄时不走 POSIX 写入；未见句柄也不证明独占。无独立受控交接前不打开原始节点、不调用私有挂载接口。

`python pilot/tools/usb_role_probe.py --storage` 是一次有起止对照的只读检查。只对 `sd` 整盘读 sysfs；链接采集以机身支持的 `ls -ld`、`ls -idL` 代替不可用的 `readlink` 小程序。两轮驱动、接口类、块 inode、容量、几何与首尾角色/中断/总线不一致时丢弃。`storage.sd_devices[].block` 只提供 Linux 侧证据，`sony_usb_table` 是静态关联；不填造原厂快照。SDB 的 `memory_read` 仅允许 appFw 加载段，不能依靠其他库的映射地址读取 Fsys。

### 5.1 真机电脑与 SSD 对照

[同一 PID 的两次只读采样](../../docs/usb-ssd-fx30.md)中，改接 SSD 后 UDC 已断开，PM 挂起，未进入 Host。`--media-model` 在原有窗口内校验四处 appFw 指令并双读三项 ID 和 +852 的来源；两次均为 `1000/1010/4000` 和 0。与[冷启动写入者](media-mount-evidence.md)一致，不能证明实际识别成功后也不变化。`0x2000` 只是历史 USBDEVICE 的对照值，不以命中作为挂载或写权限。应区分 `libObj` 功能槽 0、媒体表索引 0（SLOT_1）和 USBDEVICE 媒体 ID；它们不是相同编号空间。


<a id="beets-051"></a>
### 0.5.1 真机补证：Beets 端口状态查询与供电请求的区别

- 本次从相机 `/usr/kmod/` 读取的 `usb_beets.ko`、`usb_buspwr.ko` 与上表本地样本逐字节相同；`/proc/modules` 中二者为 Live。这是磁盘文件核对，不是对运行中内核代码段做哈希。
- Beets proc 帮助列出 `3 : Get port status`。`.rela.data` 偏移 0x10 引用 `.text+0x1058`；1184–11c0 由首字节减 0x31 查半字表，字符 3 的项为 9，目标 11c4 + 9×4 = 11e8。该分支调用 5910 的 `GetPortStatus` 锁内拷贝缓存，输出连接、数据角色、电源角色和类型；未见该分支请求 PD 重配。与 A7M4 对应，触发本身是一次 proc 命令写入，非被动读取。新打印不保证缓存刚从硬件更新。
- PM 恢复后，查询前筛选日志无 `USB Beets IF Driver:` 行，单次状态命令后出现同组 `Disconnected / Data Role : Unknown / Power Role : Unknown / Type : NOT_CONNECTED`。用户报告 SSD 物理直连；这是未报告逻辑连接，不证明拔线或线材故障。日志时间与 uptime 不直接相减。查询后仍为待机、Host 0、PORT1 0、两级休眠、无盘。
- 这组状态不能还原先前端口配置，尤其不能据 `Unknown` 选择恢复参数。没有请求 `SetPortRole`，也没有重置、翻转或强制电源输出。后续需要确认端口独占与可验证的原策略恢复，协商后另核对同次 CC、Source 和 VBUS。


### 端口策略回读：初始化默认值不是事务前像

以下偏移来自与本机 `/usr/kmod` 字节一致的 FX30 6.01 模块，均为离线证据。未发送端口策略请求。

- `usb_beets.ko`：2fa4–2fb0 清零临时缓冲区并提交 0x16，`.rodata+0x640` 的编号及 `+0x648` 指向 `.rodata.str1.8+0x1070`，即 `Read PD_STATUS`。3004–3014 提取首字节的位 1:0、4:3，存入 `.bss+0x350` 对象的 +128/+132。失败记录路径也会落到 3004，故全零并不证明测量有效。3030–3040 在普通分支检查掩码 0x1b 后等于 9 的特例，30c0–30d4 重新配置并将这对缓存清零。5bb8 仅读取这对值，并非每次从端口重读。不能把它们当成任意时间点的完整策略。
- `usb_buspwr.ko`：真机 proc 帮助虽列出 `d : Get Current Port Type`，但 2180–218c、2220–2230 以首字节减 0x31 作索引；`d` 索引 0x33，`.rodata+0x10+0x33` 的有符号字节 0xdb = -37，`0x2234 - 37×4 = 0x21a0`，直接进入释放返回段。没有读端口或打印类型，不作真机写入尝试。
- [离线 Beets 对照解析](../../tools/usb_role_probe.py) `beets_delta(before, after)` 只接受同一启动周期已筛选日志中新增的一整组四行，拒绝旧日志、轮转、乱序、多组和不完整输出。只报告驱动缓存，不构造 `source_confirmed` 或 `SsdPolicy`。调用方还必须独立核对启动会话；不能用 `/proc/uptime` 与日志的绝对时间作比较。
- 第二次准备在 A/A 期间对照查询时，运行包从 `7C08562826F01CE2` 变为 `6878965DEED66690`，uptime 回落；前置检查在写入前退出。卡上校验表仅 `pilot_canvas.so`、`pilot_menu_ui.so` 的记录改变，`pilot_usbssd.so` 字节仍一致。新启动没有沿用旧接线或日志基线，当次未测 A/A 期间的 Beets 回读，后续见下。


<a id="beets-052"></a>
### 0.5.2 同次开机：E61 直连，S/S 与 A/A 的 Beets 对照

- 运行包 `632E7DF7CEEE961B`，PID 518，用户已确认接盘。先采 S/S 基线，首次 PM 写前检查发现 mmcb 写计数变化，未唤醒；重新核对同一启动、AP STBY、CP 两次空闲、媒体计数稳定及旧查询日志一致后，仅执行一次唤醒事务。
- 机身 uptime 141.87 s 读到 `auto/auto S/S`，141.93 s `on/auto A/S`，142.17 s `on/on A/A`，其后发出一次 Beets 状态查询，142.35 s 再读 `on/on A/A`。142.38 s 子先父后恢复 `auto/auto`，144.36 s 仍 A/A，150.44 s 已 S/S。期间检查点 Host=0、PORT1 双读 0、无总线设备和磁盘，Beets/vbus1/vbus0 前后均 4/0/0。
- `beets_delta` 确认休眠和唤醒各新增完整四行，组首内核日志时间分别为 78.276034、143.213038；两组均为 `Disconnected / Data Role : Unknown / Power Role : Unknown / Type : NOT_CONNECTED`。查询次序由机身本地脚本保证，不靠跨时钟换算。只能说明单独唤醒未使缓存报告连接，非 CC 电气测量或主动供电失败证据。未写端口策略、方向、DRD 或 SSD。私有记录 `pilot/local/sdb-usbssd-052-20261230-011600-f2cj3kus/pm-beets-awake/`。


<a id="port-cache"></a>
### 0.5.2 后续：原厂供电缓存和资源仲裁实测（FX30 6.01）

本轮只使用独立 [RUNSO 读数探针](../../tools/usbssd_port_cache.c)，不调用原厂方法、不读写设备寄存器、不把缓存当作供电命令回执。SDB 鉴别后核对运行包和卡上的 USB 模块、校验表、清单，检查 AP STBY、CP 两次空闲、媒体写计数和 USB 窗口。首次 `process_vm_readv` 版本返回 `-2`，无有效数据；改为只读自己进程的固定字段，双读一致才报告。运行包均为 `632E7DF7CEEE961B`。以下时间为开机秒数，**两次开机分开**：

| PID / 采样窗口 | 原厂缓存 | 同一窗口外部读数 |
|---|---|---|
| 518 / 949.73–961.12 | fd 4，accessor=0，VBUS `0:0/0:0`，type/data/power `0/0/0`，0/0 | PORT1=0，Beets/vbus1/vbus0=4/0/0 |
| 518 / 1299.67–1311.14 | fd 4，accessor=0，VBUS `0:0/2:1`，type/data/power `6/1/1`，9000 mV / 3000 mA | PORT1=1，IRQ 12/1/0。符合 `IsSinkReady` 的机身受电条件，不等于实际取电 27 W，更不是 SSD 输出；对端未核实 |
| 519 / 147.25–158.75 | fd 7，供电字段全零；新增 `cfg/start/host/pending/pause/suspend` 全零；正式 mgr96 的 used/FIFO/LIFO 全零 | PORT1=0，IRQ 4/0/0；**新启动**，不能视为上轮撤销成功 |

三组均为 Gadget、UDC `not attached`、双级 S/S、无 USB 设备或盘。第二组后 SDB 曾超时，新基线 PID 519、uptime 18.50，未发重启请求。用户随后确认电量低、手动更换电池，不能归因为 SSD 或软件崩溃。旧 fd 4 新启动指向 kikilog，探针必须从对象取 fd 并核对链接，不能写死。旧/新探针 SHA-256 分别为 `37c3a2cebefb557400704fa55f615aa49e9076e6ec47ccab3ce51b7f144ddf89`、`9714103a3eb1dae39f00e52c9be3dd14b01d4b4d4ae649d100e56521c299412c`。私有观察位于 `pilot/local/usb-cp-20261229-205756/port-cache/sample-{sb82n9yn,7x0p1sjy,vkr9jocz}/observed.json`。只对比各自 JSON 中的前后快照，不合并跨启动日志。

#### 为什么不用空闲读数授权写入

- `libUsbBusPower`：4fdc–5024 的 guard/对象槽 `1b4c8/1b4d0`；构造函数 4f50–4f58 在对象 +168（以下本条十进制）存库内 8876 的指针。+176 为 buspwr fd；+192 是 `0x11a` 的 accessor（51ec、5208、5384），**不是** `0x115` 的持有证明。+120/+128 为两组 VBUS 枚举，每组 +4 为有效标志；+136 起 18 字节为类型、数据/供电角色、两标志和合约读数（6d30–6d80、6e10–6e20）。6f98–6fd4 判断 power=1、mV≥5000、mA≥500、类型 2…6。7b30 `GetCurrentPortType` 在非空输出指针时 7b40 跳到 7bcc 记录后返回，不写结果；空指针路径也不可用。未调用它。
- `libUsbControl`：15ac0–15afc 的 guard/对象槽 30968/30970；对象 +0x100 的管理器应与 `libMWF` 表槽 68370 一致。+0x108/10c 是 Gadget 配置/启动请求位，+0x110 为 Host 位，+0x114/118 为让出和 suspend 请求，+0x40 为待完成数量；并非硬件状态。`libMWF`（SHA-256 `5b95e59183d2eb9939533915c3b315297520b12c2797b356c7db79c4ae407d1b`）3a7f0–3a7fc 经 63f90 → 67ec0。管理器 +8/10/18（十六进制）指向 FIFO/LIFO/USER，列表 +18 计数；+20/24/28/2c 为用量、ID、容量、Shadow。探针拒绝 Shadow、跨表不符、容量不为 1、USER 数与用量不一致。只采数量，不读消息体，不能识别持有人。
- `0x115 → mgr 0x96` 是功能仲裁，不是端口租约。`libInfraRemote` 7a1e4 释放后再配置 0x10；`libInfraStreamingUsb` d268–d28c 申请失败仍有启动路径。`libMWF` 39ff0–3a01c 归还时会处理下一位等待者；`libObj` 1b90c0 归还、1b90c8 才请求默认策略。`0x1e4 → mgr 0x49` 容量 2（`libObj` e94c8–e94d4），1a0d70、1a0e3c 在网络启动前即可释放。不能借用任一资源 ID 绕过独占要求。
- Beets `.bss+0x45c` 是事件更新的 PD_STATUS 缓存（4f1c），与默认角色缓存不同；4f48–4f50、4ec0–4ed4、4b80–4b9c 均可清零。配置函数 29f0 中禁用失败仍可能继续改参数，改参数失败仍会尝试启用，没有恢复原 enable 的保证。虽然机身列出 `/dev/i2c-0`，未打开或绕过 Beets；原厂 7748 的 PD_STATUS 读并非完整四参数策略 getter。没有将任一缓存、默认值或端口表读数接到 `SsdPolicy`。


<a id="e61-cc"></a>
### 换电池后：E61 直连，原厂 CC 查询（非供电请求）

用户确认 PID 518 → 519 因手动换电池，**当前** Type-C 接 SSD；换电池前的 9 V / 3 A 受电缓存不归给这次直连。复核 PID 519、运行包 `632E7DF7CEEE961B`、卡上 USB 模块/清单/校验表、AP 待机、CP 两次空闲及写计数稳定。

- uptime 367.56–378.95 s 的双读原厂缓存为 fd 7，VBUS `0:0/0:0`、类型/数据/供电/电压/电流以及 cfg、start、host、pending、pause、suspend、mgr96、FIFO、LIFO 均为 0。没有据此推断端口租约。
- 重新核对机身两份驱动文件和离线样本字节一致、模块 Live。在后一个窗口（uptime 505.95–508.87 s）仅触发一次原厂 Beets `READ_CC_POLARITY`。查询前过滤日志为空，查询后新增完整三行 `Test : READ_CC_POLARITY`、`Accepted`、`CC_POLARITY = 0x00`。查询属于一次诊断 proc 命令写入，不是被动日志采集；未直连 I²C、未设置角色、方向、PM 或 Host，未写 SSD。前后同为 Gadget、UDC 未接、两级 S/S、PORT1 双读 0、IRQ 4/0/0，无总线设备或盘。
- `usb_beets.ko` 13d8–13f4 → c830/c8b0 → bf68/bec8 → bf04，驱动命令 0x12 的描述在 `.rodata+0x5a0`，回调 7a68 经 6db0 读 TYPE_C_STATUS，不同于 `GetPortStatus` 的缓存拷贝。bf30–bf58 将 bit0 未置映射为 0；置位才按 bit1 选择 CC1/CC2。**0 表示本次没有报告逻辑连接**，不等于未插线、线坏、盘坏或策略已知。另有 SSB 特殊分支 9b1c–9b28 可不采集即返回，不能仅凭 `Accepted` 推断状态有效或泛化到其他模式。9be4 有 `wait_for_completion`，不在 UI/自动循环执行。
- [离线解析器](../../tools/usb_role_probe.py) `beets_cc_delta` 只接受同一启动追加的一整组结果；与四行缓存报告分开，不产生供电回执。私有记录：`pilot/local/usb-cp-20261229-205756/port-cache/sample-ok492rfn/{observed.json,cc-attempt.json,cc-result.txt,cc-post.json}`。

<a id="ps1008-lan"></a>
### 换电池后，同一启动的 USB-LAN 对照：Fanxiang PS1008

身份更正：用户确认此次 `Fanxiang PS1008` 正确。此前按对话暂记 E61 的接线描述不是型号核验；不要推断任何时点发生过换盘，也不要将此次结果算作 E61 验收。固件 FX30 6.01，运行包 `632E7DF7CEEE961B`，PID 519，前后 boot ID 一致。用户在待机时手动启动原厂 USB-LAN 一次，后补充：先提示设备不符，停留在「连接失败」画面，按取消后才断电（指示灯灭）。该操作来自用户观察，未记录按键时间。Pilot 外录保持关闭，没有通过探针请求角色、挂载、打开或写入块设备。

下表仅用同一份内核日志的时间戳，原始增量已核对前缀，补充同一时段驱动与分区行。`host init` 为零点：

| 内核秒 | 观察 |
|---|---|
| 1381.594045 / 1381.834541 | `u2phy_adjust usb:typec`，后见 `dwc3_drd_notifier event = 1` |
| 1381.835132 / 1381.838757 | DWC3 `host init`，`fusb_try_start_host ... lc=44` |
| 1382.204092 / 1382.235417 | 2-1 SuperSpeedPlus；`usb-storage 2-1:1.0` 识别 MSC |
| 1382.246857 / 1382.305194 | `scsi host0` → `0:0:0:0 Direct-Access Fanxiang PS1008 0214` |
| 1384.363286 | `sda`：2,000,409,264 × 512 = 1,024,209,543,168 字节；后续报告块设备未写保护、写缓存开启 |
| 1384.374255 / 1384.375979 / 1384.376036 | `sda: sda1 sda2` → Attached SCSI disk → `event_connect_node 8,0` |
| 1415.652310 / 1415.652493 | `dwc3_drd_notifier event = 0` → `host exit`，Host 窗口 33.817361 秒，磁盘附加到退出间隔 31.276514 秒 |
| 1415.652748 / 1415.654183 / 1415.655194 | 退出后 +255 µs 才打印 2-1 断开，+1690 µs 节点断开，+2701 µs `Synchronize Cache(10) failed` |
| 1415.854481 | `fusb_try_stop_host gadget started` |

已证实这套机身、线材和盘在原厂会话中能读到容量和分区。未见先于 Host 退出的 USB disconnect 或过流报告；结合用户反馈，优先验证取消网络界面后释放 Host 的路径，不将 33.817 秒解释为固定超时。内核日志本身不能给出按键或物理掉电时刻，也未定位发起停止请求的上层回调。同步失败在拆总线之后，不能归因于之前的写入或推断数据损坏；产品不得靠维持 LAN 会话录像，正常停用必须先完成排空及同步。分区个数不证明 GPT/MBR、卷格式或可写性，不按序号或大小自动选卷。

- 机身首次 RAM 采样 uptime 1194.20–1379.07，共 2092 次，**没有覆盖 Host 状态变化**。上述时间线来自内核日志，不将 uptime 与 printk 直接相减。前后 IRQ Beets/vbus1/vbus0 从 `4/0/0` 到 `13/2/0`，只说明计数变化。事后确认 Gadget、UDC 未接、PM 双级休眠、PORT1 两段 0、无总线设备或盘，AP 待机、CP 两次空闲、机内媒体写计数稳定。不能声称读到了 Source/CC、实际电压或完整的原厂前像。
- [机身侧采样](../../tools/usb_lan_trace.py) v2 仅写 `/tmp_wbshd` 内存盘，最长等待 480 秒，首次观察到 Host 后独立保留最多 90 秒，最多 96 条变化/心跳。只采 sysfs、IRQ 和 FUSB 读数；不读取块内容。新短测 uptime 1683.26–1685.91，30 次，状态未变。[离线分析](../../tools/usb_host_timeline.py) 仅在同一总线绑定及正容量之后关联分区，另标退出后的缓存同步错误。私有证据 `pilot/local/usb-cp-20261229-205756/lan-capture/{kernel-usb-context.txt,result-1431.72/}`，不要提交原始日志。

<a id="ps1008-lan2"></a>
### PS1008 第二次对照：失败界面保留 Host，取消后退出

用户确认「取消前一直亮，取消后灭」。原厂提示设备不符后停在连接失败界面；未采集按键事件，不能把某个内核时间戳指定为按键时刻。Wi-Fi SDB 暂时中断后恢复，前后 boot ID、PID 519、运行包 `632E7DF7CEEE961B` 一致。核对 `pilot_usbssd.so`、清单和校验表，AP 待机、CP 两次空闲、写计数稳定。未启动 Pilot 供电或外录，未打开块设备。不能把本次原厂会话当成产品接入方法。

**采样器时间轴**（`/proc/uptime`，31 组变化与心跳，1938 次循环，每组不是原子快照）。下表均为实际观察时刻，非精确转换边沿：

| 秒 | 观察 |
|---|---|
| 1795.89–1966.44 | `USB_HOST=0 USB=1`；父/DWC3 `auto/auto`、S/S；UDC not attached；PORT1 两段均 0；无盘 |
| 1981.38 / 1981.48 / 1981.58 | PORT1 两段均 1，DRD 仍 0；子设备 `resuming` → `unsupported` → `active`，UDC 消失。`unsupported` 不可当作 active |
| 1981.85 | 首见 `USB_HOST=1 USB=1`、DRD=1、双 root hub；**11 组 Host 快照**全是 `auto/on`、A/A、UDC absent、PORT1 双高 |
| 1982.26 | 2-1 `152d:0583`，接口 2-1:1.0；VID:PID 不作为唯一盘身份 |
| 1984.41–2047.62 | **8 组**均有相同 `sda/sda1/sda2` 及下表几何。Beets 计数 17→19，未见 USB 重枚举 |
| 2054.05 / 2054.17 | `USB_HOST=0 USB=1`、DRD=0，已无盘，先仍有 USB 设备，随后总线空；仍为 PORT1 双高、UDC absent、A/A。**Host 位清零不等于供电已撤或 UDC 已恢复** |
| 2054.27 / 2059.22 | 首见 PORT1 双低、UDC not attached、`auto/auto`，当时仍 A/A；约 4.95 秒后观察到 S/S。Beets/vbus1/vbus0 从 13/2/0 到 22/4/0 |

**独立内核时间轴**（不与上表相减）：`host init` 1982.808632；+0.375506 s SuperSpeedPlus；+0.417026 s MSC；+2.545440 s 容量；+2.552308 s 两分区；+2.554038 s 附加磁盘。`dwc3_drd_notifier event=0` 2055.039941 → `host exit` 2055.040331（持续 **72.231699 s**）→ +490 µs USB 断开 → +913 µs 节点断开 → +2938 µs 缓存同步失败 → 2055.194549 `gadget started`。两次窗口分别为 33.817361 和 72.231699 s，未支持固定约 30 秒自动退出假设。两次同步失败都在退出之后，不能靠网络错误界面保持录像，正常卸载必须先排空并确认同步。

| 节点 | major:minor | 首扇区 | 扇区数（512 字节） | 字节数 |
|---|---|---:|---:|---:|
| sda | 8:0 | 0 | 2000409264 | 1024209543168 |
| sda1 | 8:1 | 34 | 32734 | 16759808 |
| sda2 | 8:2 | 32768 | 2000375808 | 1024192413696 |

三个 `ro` 都为 0。几何与小保留分区加数据分区的布局相容，但**未读分区类型、GPT 表、文件系统或原厂挂载回执**，不指定可录目标。PORT1 双高先于 Host，不能从中得出 PD 合约、Source 身份、CC 方向或可恢复的策略前像。原始记录只在 `pilot/local/usb-cp-20261229-205756/lan-capture-v2/result-2088.78/`；`verify-lan2.py` 验证同启动、顺序、双读、几何与时间线。

<a id="ps1008-gpt"></a>
### PS1008 转接 Windows：分区与只读 exFAT 候选实测

同一用户确认的 Fanxiang PS1008，电脑侧 USB、非系统盘、非启动盘，整盘 1,024,209,543,168 字节、逻辑 512 / 物理 4096 字节。Windows `Get-Disk / Get-Partition / Get-Volume` 与机身两分区起点、长度完全一致。`G:` 是此时这块 SSD 的数据卷，**不是相机卡，不能用作 Pilot 部署盘**。盘号和盘符均非长期身份。

- GPT 主备头 CRC、主备分区项数组 CRC 和数组逐字节核验一致。保护 MBR 的长度是 `0xffffffff`。第 1 项为 Microsoft Reserved（34..32767），第 2 项为 Basic Data（32768..2000408575），均无属性标志，卷后剩 688 扇区含备份 GPT。无其他分区。
- 第 2 项 Windows 报告 exFAT；实盘主备引导区检查均通过，二者仅使用比例字段不同，双方 VolumeFlags 为 0，扇区/簇移位 9/9，簇大小 256 KiB，卷长 2,000,375,808 扇区。未执行修复、文件枚举、格式化、写速测试或真实录制。
- 只读打开通过身份复核的物理盘，WSL 用本仓库 `usbssd_exfat.h` 编译，测试桥仅替代 `pread`，Windows 侧按预先核对的 GPT、引导、FAT、根目录和卷末扇区范围限读。两轮各请求 104 个 512 字节扇区，均得到 `first=32768 sectors=2000375808`；前后再次核对分区表和引导区。未将原始扇区保存到文件。私有入口 `pilot/local/usb-cp-20261229-205756/checkedro.ps1`，不复用盘符作为唯一依据。
- 不等价于机身 PrFILE2 读写挂载，不证明全盘健康或带宽。仅主机模拟验证拒绝错误回执及保护卷外区域。真实供电、原厂挂载及安全卸载仍需分别验收。

<a id="sink-054"></a>
### 0.5.4 候选：已知充电器对照，未接 SSD

- 用户确认处于充电状态。PID 519、包 `632E7DF7CEEE961B`。首次待机检查发现机内卡写计数变化，未运行探针。另一次稳定窗口 uptime 3596.12–3609.20：UDC `not attached`、PM 双休眠、PORT1 双高，Host=0，无总线盘。原厂缓存 `vbus=0:0/2:1 type=6 data=1 power=1 mv=9000 ma=3000`，被动观察的控制和等待计数均为 0。此为受电合约，不是实测电流、电池电量，也不是 Source。
- uptime 3928.01–3947.38：SDB RUNSO 在 tmpfs 单次执行候选模块的 `USB Host Status` 回调副本，不注册菜单。实测 `host=Sink 9000mV 3000mA; preflight=External power; record=OFF: No SSD daemon; elapsed_us=34393`。前后 AP 待机、CP 两次空闲、媒体写计数稳定；USB、IRQ 未变。非重启验收，未测 SSD。私有记录 `pilot/local/usb-cp-20261229-205756/port-cache/{stage1-mggz2oex,menu054-6w_lnxkg}/`。
- 本地原版 ELF 复核：`libSysDef` f904：`0x11a → mgr 0x99`，占 1；`libUsbBusPower` 50b0 建容量 2 的管理器，5158、532c 为申请和释放。7d70、7de8、7e0c、7e28 是 `IsSinkReady` → 申请 → 提高限流 → 启用充电，7e48–7e64 为反向流程。`libBusPower` 75e4、76d4 的 Start/Stop 对应 Gadget；`appFw` 2d9efb0 的供电设置最终走 Infra 编号 6 而非角色请求 10。均不能证明 Source 独占或原策略恢复，不调用这些接口。

<a id="ssd-054"></a>
### 0.5.4 写卡前后：用户确认已接 SSD，未枚举

新启动 PID 520，运行包 `632E7DF7CEEE961B`。uptime 39.43–57.45 s 同一 RUNSO 菜单回调返回 `host=Dev S/S Auto P1:0; preflight=No port lease; record=OFF: No SSD daemon; elapsed_us=39301`。Host=0、USB=1，UDC 未附着，PORT1 两段均 0，Beets/vbus1/vbus0 为 4/0/0，未看到总线设备或磁盘。`No port lease` 表示没有获得端口控制权，不是判定未插线，也不能凭此识别 SSD 型号。

卡上 22 项重新备份。首次写前检查遇 mmcb 写计数变化，未发送 PUT；重新检查 AP 待机、CP 两次空闲和媒体稳定后写入新 USB 客户端和校验表。22 项回读一致，包 `A61F152C36AFD648`。uptime 214.39–219.61 s 仍为原启动，端口读数不变，待机与写计数复核通过。私有证据 `pilot/local/usb-cp-20261229-205756/port-cache/ssd054-17d9oqlf/` 和 `pilot/local/sdb-usbssd-054-20261230-030254-ynzxsv07/`。未切换角色或重启。

<a id="trace-054"></a>
### 0.5.4 重启：双卡复位与供电观察器短测

- 新 boot ID、PID 520，包 `A61F152C36AFD648` 已启动。用户手动取出两卡后，同一启动再次可见 `mmcb1`、`nvme0n1p1`。`sd:` 别名未恢复；`init_fsys` 缓存盘符，不能据此判定卡丢失。临时 [routes](../../tools/usbssd_port_cache.c) 双读 Fsys 表，`ID 1 /nondev/rm2 → D:`、`ID 2 /nondev/rm3 → C:`；此映射只对当次读数有效。按当前 `C:/pilot` 核对 22/22、包完成标志、USB 12 项、七行绘制日志，未更新卡。卡上 USB SHA-256 `e8a1df55d4d00202384f2956b6dc127631391569982aa6133fcb08ed582705c3`，不是本地提取共享 Fsys 表代码后的重构产物。
- [usb_port_trace.c](../../tools/usb_port_trace.c) 仅限 SDB `MOD LOAD`（`trial` 或 `observe`）、`MOD CALL … read`、`MOD UNLOAD` 指定实例。**禁止 RUNSO、开机加载或用结果授权写入**。AArch64、GLIBC_2.17，链接 `-Wl,-z,nodelete`，避免异常 join 失败时 SDB 无条件 dlclose 释放执行代码；正常卸载先停止并 join、移除槽位，少量代码映射与 tmpfs 暂存可能留至进程退出或关机。无 USB 命令、网卡操作、挂载、读取 SSD 或采集器写盘。
- `trial` 真机：uptime 1069.412、1070.043 s，两条 `H=0/0`，缓存、仲裁、等待计数均 0，`done=1`，卸载返回 `stopped` 且槽位消失。前后 AP STBY、CP 两次空闲，媒体写计数稳定、USB 和中断未变。私有记录 `pilot/local/sdb-usbssd-054-20261230-030254-ynzxsv07/reboot-ib2izyig/trace-trial-b6shg6v7/`。
- `observe` 仅轮询 `soc:fusb_otg` 的 extcon，变化及其后约 0.5/3/8 秒核对 Host 前后值并双读事件缓存、UsbControl 和 MWF。最多 16 行，最长 480 秒、首次 Host 后 90 秒、退回后约 8.2 秒或连续三次不可读即停。时间为 BOOTTIME 毫秒，不能与内核日志直接相减。无 Host 边沿不代表没有短脉冲，缓存一致也不代表策略前像、租约或独立供电通过。

<a id="lan-source-055"></a>
### 原厂 USB-LAN 与 PS1008 第三次对照：Host 退出与 Source 缓存清零分离

机身 `A61F152C36AFD648`（0.5.4），用户手动启动和取消 USB-LAN。`observe` 返回 `done=1 rows=12`，已 `stopped` 并定向移除调试槽。H 为每次双读前后的 Host 位，BOOTTIME 毫秒，不和 printk 时钟相减：

| 采样时间 | H | VBUS 缓存 | type/data/power | mV/mA | UsbControl host / mgr96 used |
|---|---|---|---|---|---|
| 1168519、1169158、1171707、1176560 | 0/0 | `0:0/0:0` | 0/0/0 | 0/0 | 0/0 |
| 1195719、1196351、1198787、1203774 | 1/1 | `1:1/0:0` | 7/2/2 | 5000/900 | 2/1 |
| 1214376 | 0/0 | `1:1/0:0` | 7/2/2 | 5000/900 | 0/0 |
| 1215038、1217473、1222412 | 0/0 | `0:0/0:0` | 0/0/0 | 0/0 | 0/0 |

- accessor、cfg、start、pending、pause、suspend、FIFO、LIFO 始终为 0。缓存符合 DFP/Source，5000 mV / 900 mA 是参数而非负载测量，未取得 CC 方向。`host=2` 与网络请求位相符，不能复制为存储申请。Host 归零后仍有 Source 缓存，**相隔 662 ms 的下一条样本**已清；不是固定恢复时间，也不能据此判断物理 VBUS 仍高。
- 内核 `f10c0000.usb` Host 持续 18.653998 s。自 host init 起 359.027 ms 见 `2-1` SuperSpeedPlus，390.477 ms 见 MSC，471.991 ms 见 `Fanxiang PS1008 0214`，2.535062 s 见 `sda1 sda2`，2.536787 s 整盘附着（2,000,409,264 × 512 字节）。host exit 后 0.935 ms 设备 disconnect，4.534 ms 报 `Synchronize Cache(10) failed`。本次未主动挂载、未试写或录像，不能由此推断文件损坏。
- uptime 1226.17–1239.39 s，PID 520，Host=0、UDC 未附着、PORT1 双低、双级休眠，无总线盘；Beets/vbus1/vbus0 从 4/0/0 到 13/2/0。AP STBY、CP 两次空闲，机内卡写计数稳定，包与七行日志复核通过。
- 私有记录 `pilot/local/sdb-usbssd-054-20261230-030254-ynzxsv07/reboot-ib2izyig/trace-observe-14necp1a/read-y8vqx2x7/`。原始 trace SHA-256 `a6bde4f1fedd53099a1d97c5342731ee690d6babd90aad17e69f96b6f03d663b`。离线重算内核时间线与存档一致；`pilot/local/usb-cp-20261229-205756/replay055.c` 用实测缓存和**模拟** PORT1、UDC 与 Host 判定回放 0.5.5：7 条静默、4 条 Source、1 条缓存待清。可公开的等价场景见 [test_usbssd.c](../tests/test_usbssd.c) 与 [test_usbssd_daemon.c](../tests/test_usbssd_daemon.c)。

<a id="power-limits"></a>
### PS1008 主动测试：独立限时请求和回读边界

- 本地 `menu-root/system/vmlinux.bin`（SHA-256 `6c47049aff99bac2fcab2f43566a5ea26321b153d7e123bdc414e43a773d184c`）的 `strings -t x` 可见 `0x552941` 的 `drd_flip, typec_flip, ss_op`、`0x552b10` 的方向、`0x552b90` 的 SS 和 `0x556090` 的 `dr_mode`。未命中 `dual_role|usb_role|power_role|role_switch|port_role`。对 `qemu/output/dbg15/kmod/*.ko` 121 个文件的字符串核对中，`typec_register_port|dual_role_instance_register|usb_role_switch|power_role|port_role|pd_set_role` 只命中 `usb_beets.ko` 和 `usb_buspwr.ko` 的 `usb_buspw_ic_set_port_role`。字符串查找只能缩小范围，不能排除机身动态节点或证明具备端口控制权。
- [原厂观察](#lan-source-055)的 5000 mV / 900 mA 是单一 PS1008 测试目标，不是已测电压、电流或其他设备的通用配置。监督核心将目标和 1000 ms 上限随单次请求交给适配器。适配器须在修改前确保独占、现场恢复和独立到期保护；无法执行就拒绝。回读必须和同一次策略采样关联，不能用请求值回填。上次角色请求的默认恢复路径没有提供这些保证。
- 未发现可直接使用的 FX30 限时供电服务。[空口待机实测](#ap-idle-057)已通过无线 SDB 核查已注册的端口服务、可读属性和占用方；属性存在不意味着允许写入。不以原厂网络报错页保电，不要求重复既有 USB-LAN 对照。

<a id="ap-host"></a>
### 0.5.7：AP 原厂网络功能与端口供电不是同一个状态

依据 [FX30 6.01 总库](../../docs/ap-symbols-fx30.md) 的 `model_settings`、`calls_xrefs`、`string_evidence`、`virtual_methods`、`kernel_symbols`、`symbol_references`，再核对原始 `appFw.so`（`72d9136f…afb24883`）、`usb_portMonitor.ko` 和内核指令。下表 appFw 数字为十六进制相对 VA；数据段文件偏移减 `0x10000`，不是运行地址。未调用原厂函数。

| 原厂字段 | ID / 宽度（字节） | 描述符 / 单元 | getter / 停网路径调用点 |
|---|---|---|---|
| usb_host_running | 247 / 4 | 4a4d038 / 8230768 | 2931e80 / 27f1508 |
| usb_host_function | 1380 / 4 | 4a69d00 / 8761908 | 294eb30 / 27f1510 |
| usb_lan_function_internal_state | ba1 / 4 | 4a5b818 / 8345434 | 2940658 / 27f15b0 |
| usb_tethering_function_internal_state | ba2 / 4 | 4a5b840 / 8345448 | 2940680 / 27f1650 |
| is_usb_lan_function_stopping | 1384 / 1 | 4a69da0 / 876193a | 294ebd0 / 27f160c |
| is_usb_tethering_function_stopping | 1385 / 1 | 4a69dc8 / 8761940 | 294ebf8 / 27f16ac |

1. `scr7236_0016` 在 2650728、2650730 取值，265079c–2650824 和 2650828、26508bc、26508cc 的分支分别指向 `395b47b` / `3b15dfe` 和 `39d893c` / `39d896e` / `3ae1933`。**AP 运行枚举 0=运行、1=未运行，与 extcon Host 位语义相反**；功能 0=USB Ethernet、1=USB Tethering、2=INVALID。`stop_network_by_usb_host_function` 在 27f1568 比较运行枚举，27f15a8 分流。两套网络状态的原厂 `(编号,含终止符长度,名称指针)` 表在文件偏移 `41a4808` 和 `41adb48`，0/1/2/3 是 OFF、STARTING、CONNECTING、CONNECTED。单独的功能选择不证明网络已运行。
2. `model::sequence_start_bus_power` 虚表槽 2 → 2da1adc。先排除 JACK_OFF、micro，再在 2da1b48 调 Host getter，运行时进 2da1b5c 日志退出，**不是可复用的 Host 上电入口**。另一路 2da1bb4 → 2dd3b64 → 2e0b708，构造类别 6107、命令 81002，有 `send_and_wait_cmp` 字符串；不能仅按末尾命令号等同 Hotplug。`libBusPower` 793c → `UsbCtrl_StartBusPowerFunction`，763c → `UsbCtrl_StartGadgetBusPower`。未把此链当作 SSD Source 接口。
3. `usb_portMonitor.ko` 节内 2848、29ac 导入 `usb_otgcore_set_vbus`；内核文件偏移 2e4948 将 2/1 映为 0/3 并调用 2d2678 `usb_otg_set_vbus`。后者成功分支 2d2698–2d26ac 将布尔量写到内核对象 +72（十进制）后返回，外层还会按变化通知。这里没有看到 Beets 策略申请、供电合约或独占回执，不能用函数名推断是物理 5V 开关。
4. [AP 读取](usbssd_ap.inc)只经 Pilot `memory_read`，核对原厂或 Pilot 扩展的首段尺寸、第二段、六个 getter 的完整短指令、描述符及正反双读。只有 `1,2,0,0,0,0` 不触发本层否决，**不代表物理空口或端口授权**。不阻断停用和弹出。SDB [一次性探针](../../tools/usbssd_port_cache.c) 可选 `ap` 参数，在端口缓存前后各做一轮 AP 核对；失败或变化不报告一致值。旧的 12 条记录没有这些字段，不补造。

复核：在仓库根目录将 `FX30_STOCK_DB` 指向私有 `symbols.sqlite3`，运行 `python -B -m unittest pilot.tools.tests.test_usb_ap_symbols`。给模块回归传入 `PILOT_TEST_USB_APPFW`（原版 appFw.so 绝对路径）可额外校验指令、两组枚举和表项。

<a id="ap-idle-057"></a>
### 0.5.7 一次性探针：FX30 6.01 无连接状态基线

机身启动日志 `B595FB4583B23024`，16 个模块，USB 第 14、12 项，七行布局。卡上 `pilot_usbssd.so` 仍是 0.5.4（`e8a1df55…582705c3`）。本次只通过无线 SDB 运行 `usbssd_port_cache.so ap`（`1fa3e915…9a162d2c`），没有替换启动模块。开机后 323.73–342.50 s 的两次探针结果逐字一致，前后核对同一 boot、im.elf、AP STBY、CP 两次空闲、介质写计数稳定；没有请求 Host 或 Source。

```text
cache_only fd=4 accessor=0 vbus=0:0/0:0 type=0 data=0 power=0 mv=0 ma=0 cfg=0 start=0 host=0 pending=0 pause=0 suspend=0 mgr96=0 fifo=0 lifo=0 ap_run=1 func=2 lan=0 tether=0 stop=0/0 ap_veto=0
```

- `USB_HOST=0 USB=1`，UDC `not attached`，两处 PORT1 都为 0，父控制器和 DWC3 为 `auto/auto`、`suspended/suspended`，无 USB 总线和磁盘。AP 读数与原厂网络未运行相符，不能仅凭这些字段判断是否插着未供电的 SSD。
- 同一启动下 `im.elf` 的 fd 4 指向 `/dev/usb/buspwr`，另持有 `otgcore`、`event`、`usbcore`、`kikilog`。`/dev/usb/portmon` 和 `buspwric` 存在，不等于可独占。`/sys/class` 未见 `typec`、`dual_role_usb`、`usb_role`，`power_supply` 目录为空。`usb_portMonitor` 参数 `buspw_ic_enable=1`、`circuit_type=255`、`need_dpdm_flip=0`，仅为读回的配置，不是 VBUS 实测值。没有写参数或对设备节点发控制请求。
- 更换 0.5.7 并进入新启动 `05182C9EC0952EB6` 后，无连接状态再次通过两次 `ap` 探针和前后 AP/CP 待机核对。与上段相比仅 `fd` 从 4 变成 7，复核仍指向 `/dev/usb/buspwr`，不能跨启动硬编码文件描述符。两次启动不合并计算 IRQ 增量。
- 用户确认 PS1008 直连、灯灭后，无线 SDB 读到另一启动 `5CA050CD8B6FBC3E`（22 项复核，较上包只有 canvas、menu_ui 两个二进制变化及相应清单变化，USB 仍为 0.5.7）。开机后 139.32–174.05 s，AP 待机、CP 空闲，`ap` 两次均与上次无连接读数相同，`ap_veto=0`、`host=0`、`mv=0 ma=0`，PORT1 双低、双级休眠、无磁盘。仅证明采样时未见 Host 或供电合约；不能推断电缆未接、插入时没有中断或端口物理电压。没有启动 USB-LAN、申请供电或写盘。


<a id="lan-session-058b"></a>
### 0.5.8b：连接失败画面的 AP 语义复核

2026-12-30 的一次完整原厂 USB-LAN 窗口中，盘出现时 AP 六元组为 `0/0/0/0/0/0`，同时 Host manager=2、PORT1=1、双级 PM=`AA`、Source cache=`type=7 data=2 power=2 mv=5000 ma=900`。这不是“没有 USB-LAN 资源”，而是网络连接未成功时 AP 网络状态为空闲；旧只读门控把 `a[2]` 必须为 1..3，导致 `not_lan`，未发出磁盘请求。

修正后的门控仍不调用原厂网络/供电入口。全零表示原厂 Host 正在运行、选中 Ethernet、网络 OFF，**不是 AP 空闲**。`1/2/0/0/0/0` 才是进入观察前的空闲基线。候选仍要求 Host/Source、端口缓存、唯一 PS1008、几何、未挂载、无 Fsys/native owner 以及前后快照一致。

<a id="host-storage-059"></a>
### 0.5.9：机身快照的原厂存储占用检查（仅离线）

机身 `libInfraUsbHostStorage.so` 的 `GetInstance` 在 `0x48fc..0x4938` 引用初始化标志 `0x17368` 和对象指针 `0x17370`。`0x47fc`、`0x3918`、`0x3924` 定位对象内 `+0x88` 的 HostStorageInfo，构造代码 `0x4d44..0x4d4c` 设置虚表地址 `base+0x16b98`。`0x4ea0/0x4ea8` 分别读子对象 `+0x30/+0x31`，删除路径 `0x4f1c` 只清后者。不能用 valid 清零代替 opened 清零。地址均为此映像的 ELF VA。

[只读检查](usbssd_host_storage.inc)使用当前进程已映射对象，验证唯一库路径、程序头、19 个指令字、初始化标志、指针和虚表；双读并比较。没有创建对象、调用原厂方法或查询其他进程。这不是排他锁，瞬时竞争仍有可能，故保留独占打开、Fsys、句柄、服务和读前后状态检查，不用于授权写入。`libUsbBusPower.so` 的 `0x6d48/0x6d60` 证实 `+148/+149` 是状态字段，两个字节均在已有的 34 字节读取范围内。
