# FX30 6.01｜原厂 USB-LAN 启停与 USB Host 供电证据

**结论：可作为对照的是原厂菜单的完整启停流程；没有证实可供 Pilot USB SSD 独立、安全、随时取消的供电入口。** appFw 可以撤销排队中的 Start，但不能据此撤销已经下发的 Host 请求。NSE 在等待启动完成时明确拒绝 Stop。启动完成后可以请求停止 LAN，但 Host 由多个功能共享，Stop 完成不等于物理断电。不要把下面的地址当作可调用 ABI。

## 给原厂菜单对照的判据

只观察用户正常操作的「进入 USB-LAN → 等待结果 → 原厂停止/退出」，与进入前基线比较；不要在启动中抢发 Stop。记录时间顺序，分开看以下信号：

| 观察层 | 启动 | 停止 | 不能据此判定 |
|---|---|---|---|
| AP 模型 | `usb_host_function=0`，`usb_host_running=0` | 通常恢复 `2`、`1` | 真正上电、下电或枚举成功 |
| NSE 完成 | `0x5101`，检查 `+4` 结果、`+8` callId | `0x5102`，同样检查结果；`0xE0000007` 是拒绝 | 仅凭日志文字或收到了消息就算成功 |
| 设备识别 | 区分 `0x5201` 和 `0x5203`，另看实际 USB 设备、块设备 | 设备消失、其他 Host 用户是否仍在 | 非网卡不受 LAN 支持 ≠ 没供电；块设备存在 ≠ 可安全录制 |
| 电气 | 单独记录可用的 VBUS/电流实测 | 与原基线比较 | `power/control=on` 不是 VBUS 电压读回 |

若只有 AP 状态、收到失败码、超时或无法确定其他用户，结论保留为未知，不重放、不强停。本文只记离线实证，不包含主线机身短测，也不预设菜单测试结果。

## 1. appFw：用户入口和实际取消边界

以下无前缀地址均为本节 ELF 的十六进制相对 VA；`FO` 为文件偏移。appFw 私有函数名由原厂签名字符串、RTTI 槽和指令交叉确认；仅有短日志名的函数不补造 C++ 原型。

- `scr7216_0001_controller` 的 RTTI 槽 2/3 为 `0x2607a38 / 0x2607560`。前者 `0x2607b08` 读 `selecting_usb_host_function`（ID `0x1387`），非 2 时把选择写给 `usb_host_function`（`0x1380`）并通知；等于 2 则跳过这次写入。`is_boot_usb_ether`（`0x151a`）只决定这里的 `0x1f4/0x64` 分支，**两支均到** `0x2607bc4` 启动。槽 3 在 `0x260761c–0x2607650` 对传入 ID `0x1ba/0x1bc/0x1bd/0x1be` 跳过停止，其他值走停止。
- `scr7216_0012_controller` 槽 2/3 为 `0x2610c40 / 0x2610c84`；`0x2610c6c` 启动，`0x2610c88–0x2610c90` 对 `0x1b6/0x1b7` 直接返回，否则 `0x2610cb0` 停止。**换页并不总是 Stop**。数据库 `calls_xrefs` 对下面两 wrapper 分别有 2、34 条直接引用，不代表只有这两个界面能停止。
- `0x27674a0` 将 `0x8220490` 写到局部对象首字，`0x27674b0` 为 `ret`。外层 `0x2854f64 / 0x28568e8` 分别带跟踪号 `0x1794 / 0x1797`，从 `[x0]` 取 detail 对象再调用 `0x2854da0 / 0x2856424`。签名字符串 `0x37a0400 / 0x37a02a8` 明示 `void model::model_api::detail::start_usb_host()`、`void model::model_api::detail::stop_usb_host()`：有隐含 `this`，无显式端口参数、无成功返回值。外层还包有模型上下文，不能当无参 C 函数。
- `0x2931e80` → `usb_host_running`（`0x247`，VA `0x8230768`，u32），`0x294eb30` → `usb_host_function`（`0x1380`，VA `0x8761908`，u32）。启动见 running=0 跳过，正常分支 `0x2854e80/90` 排入资源和启动序列，`0x2854ec8` 写 running=0；停止在若干网络处理后才于 `0x2856590` 检查 running=1。走完调度后 `0x2856738/6770` 写 function=2、running=1。这是模型状态，不是硬件回执。function 0=Ether、1=Tethering、2=Invalid；启动不会自动保证选中 Ether。

### Stop 有三种不同效果

`0x285667c–0x28566c0` 与 `0x2856888–0x28568a8` 的实码分支：

1. `0x27385e0(0x229)` 遍历前级队列，找到包含该 ID 的组即释放整组，未命中者重新入队，返回是否删除（`0x2738670–0x27386d8`）。命中跳到第 3 项的短路分支。
2. 否则 `0x2c0d0bc(manager,0x229)` 检查调度器。列表命中：调用虚槽 `+0x20`，清理、析构、摘链，置返回 1。当前对象 `+0x398` 命中：返回值改为 **2**，调用虚槽 `+0x18`（`0x2c0d1b0–0x2c0d1e0`）。未命中为 0。`sequence_start_usb_host` 地址点 FO `0x46e6948`，槽 3=`0x2db2558`、槽 4=`0x275d060`，两者均仅 `ret`。**当前对象的取消钩子不向 NSE 发送任何撤销。**
3. 前级已删或调度器返回 1 时，发 28 字节、首字 `0x3001f` 的模型消息（`0x2737e44`），跳过 Stop 序列；返回 0 或 2 才把原 function 交给 `0x275165c` 排入 Stop。两路都到 `0x27541ac` 排入资源释放。后排 Stop 不等于中断当前等待，也不保证 Stop 已在 NSE 执行。

### 从调度号到 run 的闭环

| 内部 ID | 任务构造/调度入口 | 原厂序列及行为 |
|---|---|---|
| `0x268` | `0x27540fc → 0x27232fc` | `model::sequence_acquire_netsetting_usb_host_start::run()` `0x2b56b88 → 0x2de28d4 → 0x2e80548` |
| `0x229` | `0x27515ac → 0x2721dc4` | `model::sequence_start_usb_host::run()` `0x2db255c`；构造 `0x2cb85c8` 从 getter `0x294eb30` 取当时的 function，存 `this+0x1bc` |
| `0x22a` | `0x275165c → 0x2721e1c` | `model::sequence_stop_usb_host::run()` `0x2dc98d8`；构造 `0x2cb8ae0` 从传入参数首字复制到 `+0x1b8/+0x1bc`，不是重新读已清掉的 function |
| `0x269` | `0x27541ac → 0x2723354` | `model::sequence_release_netsetting_usb_host_start::run()` `0x2d59c64 → 0x2de2914 → 0x2e80164` |

校验方法：名字数组 VA `0x4116fb8 + 8*ID`，例如 Start/Stop 的 FO `0x4108100/108`。另一个表 FO `0x41554a0/4b0` 的相邻数值是 `0x22a/22b`，**不能直接当内部 ID**。`0x2bd164c–0x2bd1684` 从 GOT `0x4718100` 取 VA `0x4a45280`，按 `16*ID` 查成员函数；Start/Stop 重定位 `0x4a47510/20` → `0x2cb8a64/0x2cb8f9c`，分配 `0x1c0/0x1c8` 字节、调上述构造，再调 `0x2c0d2f4`。两个 `run()` 都是虚槽 2、返回 void。

资源层另有实证：`0x2e80548` 对 `0x1e4` 走 `0x2e8024c → MWF::RsrcAcsr::Acquire`（`0x2e803b4`），底层 0 或 `0x9003` 映射为 `*out=0`，其余为 2；`0x2e80164` 同号走 `0x2e7ff44 → Release()`（`0x2e80038`），仅 0 映射为 0，其余为 2。两处 `run()` 传入栈上输出，返回前未检查它。此处是网络资源，不是 VBUS 租约。

## 2. appFw ↔ libNetServiceEther：同步投递后仍需异步完成

Ether 分支的顺序由 `0x2db2644/2650`、`0x2dc99d0/99dc` 四个 BL 确认。下表 Q 为 appFw `u32[VA 0x9690864]`，不是地址本身；另有 G=`u32[0x9690768]`。

| appFw wrapper → 实现 | 日志名 | 实参和副作用 |
|---|---|---|
| `0x2ddd384 → 0x2e82ac8` | `reg_notify_usb_host_ether` | 向 `0x0293878c` 发 `0x118` 字节，`+0=4,+8=Q`；再 `osal_reg_sync_msg_queue_cb(Q,&handle,0x2e81318,NULL)`。handle VA `0x9690848`；注册标志 `0x9690840`，未据返回码决定置位 |
| `0x2ddd344 → 0x2e82a1c` | `start_usb_host_ether` | `0x2eafed4(buf,0x14,0x0293878d,Q,0)`，首 u32=`0x5001`，其余清零；再 `0x2eb0258(reply,0x10,Q)` |
| `0x2ddd3c4 → 0x2e82b88` | `stop_usb_host_ether` | 同目标、长度和 Q；首字 `0x5002`，末参 **1** 仅控制同步发送后拷回缓冲（`0x2eb0004`），不是取消位；再等同样的 16 字节回复 |
| `0x2ddd404 → 0x2e82c34` | `unreg_notify_usb_host_ether` | 向 `0x0293878c` 发 `+0=5,+8=Q`；`0x2e82cd8` 取的是 **G**，配保存的 handle 调 `osal_unreg_msg_queue_cb`，然后清标志。Q/G 来源槽不同，运行时值是否相同未证 |

- 两个请求都先走 `0x2e80eb8`，读 `/setting/sen/smode`，读到至少两字节且前缀为 `UU` 时打印 `USB Force mode. do nothing.` 并跳过发送和等待；打开失败或不足两字节返回 0。该检查不在外层注册/注销之前。
- `0x2eafed4` 分配、设置消息源、复制、`osal_snd_sync_msg`，但请求方不检查其状态即进接收。`0x2eb027c–280` 是 `osal_rcv_msg_tmo(Q,&msg,-1)`，非有限超时。`libosal_uipc.so` 的本地等待支路 `0x64e0 → 0x663c–6644 → do_sleep_tmo 0x8848`，`-1` 在 `0x8940` 置空超时指针。接收辅助函数可返回 OSAL 错误或 0；两处请求方均不解析 reply ID、结果或 callId。无据保证缺失完成时会自行退出。
- `notify_event_callback_ether_host` `0x2e81318` 复制 16 字节；`0x5101/5102` 都打印 **同一条** `Start_USB_HOST Comp Recved.`，先转投 Q 再转投 G（`0x2e813d8/378`）；`0x5201/5203` 另转为 `0xa/0xb` 后走 G。不能由这条日志判定方向或成功。Stop 回来还会写 `ftp_network_error_type`（`0xb82`，Ether=`0xe`、Tethering=`0xf`），并按 `this+0x1c0` 写 `ftp_transfer_state`（`0x6cb`，非零→0、零→9），最后发 `0x3001f`；function=2 直接进后半段，不发 Host Stop。

## 3. libNetServiceEther.so：拒绝、延后、完成是不同状态

`0x9ecc–9ee4` 把 `0x0293878d` 注册到 `0xa3f8`。`0xa4e4–a528` 调 `NseMiscGetUnifiedIdFromApiId`（`0xda94`，`0xdb20/70`），将 `CT_ID_ASYNC_REQ_START_USB_HOST/STOP_USB_HOST` 的 `0x5001/5002` 转 `0x301/302`，源 QID 存内部 `+0x10`，20 字节请求复制至 `+0x18`，投递后把原请求 `+4` 清零。**同步回复不是 Host 完成**。`NetServiceEtherMainThread(void*)` `0xc3a0` 查 `msgTable_UsbEvt`（FO `0x1a658`，`0x301..307`），`0xc668` 调 `UsbPort::execStateFunc(ST_INTERNAL_MSG*)` `0xfe64`，跳表 `0x157ac` 将 Start/Stop 分到当前状态虚槽 `+0x18/+0x28`。

下列 `UsbPort::` 状态处理器参数均为 `ST_INTERNAL_MSG*`。状态指针由构造 `0xfaf8` 确认。`NseUsbSendApiComp(unsigned int, NetServiceEther::ST_MSG_ASYNC_COMP*)` `0xfa04` 发送 16 字节，已证前三个 u32 为 `+0 ID / +4 result / +8 callId`。内部 `+0x20` 即请求 `+8`，appFw 两包均为 0，不能用于区分重复请求。

| 状态与函数 | 指令实证 |
|---|---|
| `Idle::funcStartHostReq` `0x10e60` | 先 `NseApiRegistNotifyHotplugEvent(1)`，失败回 `5101/E0000004`；再 `NseApiSendAsyncHotplugMsg(DefHotplug::AsyncCmd*)`，失败回 `5101/EFFFFFFF`。成功保存 QID/callId（`0x10e54`，状态对象 `+0x18/+0x1c`），转 `WaitStartCmp`，本地返回 0 只表示已提交 |
| `WaitStartCmp::funcStopHostReq` `0x100b4` | `0x100bc–100e8` 直接构造 `5102/E0000007/请求callId`；发送成功处理器返回 **0**，发不出返回 **-1**。没有投递 Stop、没有 changeState、没有清掉原 Start。`Idle` 的 Stop `0xffbc`、`WaitStopCmp` 的重复 Stop `0x101ac`、`StartedUsbHost` 的重复 Start `0x10228` 也用该拒绝码 |
| `WaitStartCmp::funcStartHostCmp` `0x10644` | 从内部 `+0x18` 指向的 `MWF::ObjMsg` 读有符号 `0x1000`；值 0 回 `5101/0`、转 `StartedUsbHost`，缺失或非零回 `5101/EFFFFFFF`、回 Idle。先发完成再切状态，发送失败也走 changeState |
| `StartedUsbHost::funcConnectDevice` `0x108c0` | `recognizeConnectedUsbDevice` `0xfd24` 取 `0x110d/110e` 两个 u16 对表。失败或无匹配可发 `0x5203` 进入 `ConnectedUnsupportDevice`；支持路径进入 `WaitBorschtConfComp`，其 `funcBorschtEtherConfComp` `0x10bf8` 可发 `0x5201`。识别晚于 Host 启动，未证明 SSD 会被当网卡 |
| `StartedUsbHost::funcStopHostReq` `0x110fc` | Hotplug 投递失败回 `5102/EFFFFFFF`；成功由 `0x110f0` 保存停止 QID/callId，转 `WaitStopCmp`。`ConnectedUnsupportDevice::funcStopHostReq` `0x115b8` 也有实发 Stop 路径 |
| `WaitBorschtConfComp::funcStopHostReq` `0x11b30` | 已进入配置阶段时才有这种延后停止：保存请求，转 `WaitBorschtConfCompToStop`，等 `funcBorschtEtherConfComp` `0x117c8` 再发 Stop。不是等待最初启动时的取消机制 |
| `WaitStopCmp::funcStopHostCmp` `0x10760` | `0x1000=0` 后还要 `NseApiRegistNotifyHotplugEvent(0)`，成功才 `5102/0 → Idle`；缺参或注销失败 `EFFFFFFF`、底层非零 `E0000004`，失败目标为 `StartedUsbHost`。不能把失败后的逻辑状态当成实际电压 |

## 4. libObj.so：另一个网络客户与下游 Hotplug 不是同一层

**并行客户。** `0x1b11bc` 的 `startFuncCmd` 字符串分支把 `USB_HOST_ETHER` 映为 `0x3a54:0x4000` 参数 `0x1300=1`（Tethering=2），通过 `MWF::ObjIf::IssueCommandAsync` 交给对象，不是 appFw 的直接调用点。`0x1a0c50/0x1a0dc8` 对 1 走 `0x1a08b4`，先 `0x1a5c28` 注册；`0x1a0a50` 依 `[this+0x1e4]==1` 走 `0x1a091c`。两者也发 `0x5001/5002` 到 `0x0293878d`，但 **callId=1**，源 `[this+0x98]`。`0x19e500` 分配失败返回 6、发送失败 2、正常 0；`[this+0x1d4] != 0` 甚至不发送也返回 0。`0x19dd9c → 0x1b4964` 将 `5101/5102` 转为 `8700/8701`（`MID_USBHOST_ETHER_START_FUNC_CMP/STOP_FUNC_CMP`），原 16 字节作为 `MWF::Struct` 参数 2 异步转发。不是无上下文的供电 API。

**下游转接。** NSE `0x10f24–10f78 / 0x11124–11178` 构造 `DefHotplug` 类别 `0x6101`，Start/Stop `0x81002/0x81003`，`0x1109` 为 type 8 的 unsigned **1**。`0xb17c` 将两个对象指针组成的 16 字节包同步交给 `0x00c881bb`。libObj `0x1b6e8c` 注册该队列，GOT `0x262918 → 0x1bb97c → 0x1bb8d8` 按类别分派；接收循环 `0x1b6fd8 → 0x1bbddc → 0x1bb98c`，`0x1b7104` 把两命令转为事件 0/1。

- FSM 表 FO `0x250f08/20` 对应 `0x1b80cc/0x1b85bc`。Start 在 `0x1b8108–8134` 读 kind，设置 `this+0x158+0x14*kind`，把 **`1 << kind`** 传给 `0x1bc69c`；另一条进入动作 `0x1b7d38` 先检查前置请求，也在 `0x1b7e58` 传同一位掩码。Stop 清该标志，kind=1 经 `0x1b8648 → 0x1b7a1c → 0x1bc894` 传同一掩码。故 LAN 在下一层是 **2，不是 1**。
- `0x1bc69c/0x1bc894` 发送 `DefUsbControl` 类别 `0x6103`、命令 `0x85002/0x85003`、`0x1008` 为 type 7 的 int 掩码。`UFW::MsgSender::SendAsyncCmdAndWaitCmp` 后比较 `0x95002/0x95003`，取 `0x1000` 有符号结果。Stop 在 `[this+0x120]==0` 直接返回 0，不发消息；有 `0x1007=true` 才另触发内部事件 `0x10`。回上层 Hotplug CMP 是 `0x91002/0x91003`，带 `0x1000`（`0x1b73a0 / 0x1b7a7c`）。不能以本地返回 0 推定断电。
- 模块加载与单次 LAN Start 不等价：接收循环前 `0x1b6f70 → 0x1bbe80` 检查 `+0x14d`，`ufw_ko_insmod(table,8)`，失败尝试 `ufw_ko_rmmod(table,8)`；GOT `0x262f90 → VA 0x2519c8`，FO `0x2419c8` 步长 `0x20`，依次为 `xhci-hcd / xhci-plat-hcd / usb_current / scsi_mod / cdrom / sr_mod / sd_mod / usb-storage`。这说明原厂有装载路径，不证明本次已加载或磁盘可用。

## 5. USB Control 与实际 Host 请求

- `libUsbControl.so` 的 `UsbControl::getParamFunction(MWF::ObjMsg*)` `0x15470` 取 `0x1008`。`actionIfStartHost(UFW::Fsm*, int, void*)` `0x15f5c` 检查 `+0x110` 共享掩码；重叠报 6，不重叠先 OR，原掩码非零可不再启动硬件。首次路径 `0x15fd4–15fec` 调 `UsbIfWrapper::GetInstance()->StartHost(0)`，底层 0/非零映为完成参数 0/6。`guardStopHost` `0x16538` 判 `(active & ~requested)==0`。`s_tbl_STATE_ID_HOST_START` VA `0x2f9f0` 的事件 4 有 guard 转移和后备 `actionStopFunction` `0x162b0`，后者有交集就清位报 0，**不调 StopHost**。退出动作 `actionIfStopHost` `0x16098` 才调 `StopHost()`，同样映射 0/6，另加 `0x1007=true`。
- 电压旁路并非通用电源键：两边分别读 1 字节 `UFW::Backup::Read(0x00ca0002, …, 1)`，仅返回 1 且值 1 才在启动前 `SetupVoltage()`、停止调用后 `RecoveryVoltage()`。`0x15468/460 → sendFrontVmodify(unsigned char)` `0x15368`，参数 1/0，6 字节同步消息到 `0x82c408c5`，值在 `+5`，检查 `+2`；不据函数名认定这就是 VBUS 开关。
- `UsbIfWrapper::StartHost(int)` `0x17f90` 保存参数到 `+4`，`StopHost()` `0x17fa8` 复用。两者进入 `doSyncStartStop(UsbIfWrapper::OP_TYPE,int,int,int)` `0x18a1c`，分别 `(0,100,0,3)` / `(1,100,保存值,3)`；`doStart`/`doStop` 非零直接走清理，0 才 `osal_rcv_msg_tmo(...,-1)`。回调 `0x18710` 对 `0x10000/0x10001` 投递第三参数的 4 字节结果；等待方取首字，释放消息和动态队列。该等待没有独立取消句柄。
- `libInfraUsbCmn.so` 的 `usbif_initialize` `0x17b28` 安装接口槽。`+0x48` → `0x17728` 选择端口 0，`+0x20` → `0x1781c` 通过跳表把 3 映为 `CUsb::setSpeed` 枚举 0；`+0x10/+0x18` → `0x173a4/0x179d0`。DID `100` 走 `CUsbSvc::start` `0x1373c → start_host` `0x11608`，`0x32fd8` 重定位把 `CUsbSvc::createHost(CUSB_MES*)` `0x14030` 交给 `CUsb::request`。停止由 `CUsbSvc::stop` `0x12324` 匹配 Host DID 后进入 `stop_host` `0x116a0`。
- `createHost` 在 `0x14060–a4` 对 `/sys/devices/platform/soc/f1080000.usbs/f10c0000.usb/power/control` 写 `on`，`mes_stopHost` `0x10c6c` 在 `0x10e10–5c` 写 `auto`。Host 路径另见 `0x14334/348` 的 ioctl `0x4001e30c/0xe306`、`0x116c8` 的 `0xe304`。**不能用 sysfs 字符串替代整条事务**。`/dev/usb/cur` 的 `0xee01/0xee00` 受 `+0x198` 条件限制（`0x14550`、`0x143d0`），该字段关联 `get_host_testmode_cid` / `check_start_host_testmode_cid`；不是普通 LAN 必走的开关，也没有实测电压、电流或持续时间。
- 存储另有生命周期：`libInfraUsbHostStorage.so` 的 `UsbHostStorage_Init` `0x3718 → HostStorage::PreInit()` `0x38c0` 注册 `0x00ee81bc`，尾调 `usbhmscif_init(1, HostStorage::funcHostMscIfCb)`；`HostStorage::Exit()` `0x49e8` 调 `(1,NULL)`。`libInfraUsbCmn` 的 `usbhmscif_init` `0x1bff8` 管理回调和共享对象；Host DID 路径 `0x17518` 查 `ptbl_host_did_to_fid` 和 `ptbl_usbif_user_ops_host`，首项指 `usbhmscif_user_ops_dvd`，其首槽 `0x1bdf0` 检查已有上下文再 `usbif_register_host(...,0,...)`。故不能从「有 usb-storage.ko」直接推导「LAN 会接管 SSD」或「只需补一次供电调用」。

## 证据范围

只读 `pilot/local/ap-symbols-601/analysis/symbols.sqlite3`（`mode=ro&immutable=1`）与本地 `qemu/output/dbg15/lib/` 原厂 AArch64 ELF。按 `objects.sha256` 逐个核对完整散列，以下为十进制 obj 和 SHA-256 前 16 位：

| ELF | obj | SHA-256 前缀 |
|---|---:|---|
| appFw.so | 160 | `72d9136ff0ace1a1` |
| libNetServiceEther.so | 251 | `203b084190a968c7` |
| libObj.so | 254 | `b8c1cd83c697bc84` |
| libUsbControl.so | 263 | `2bf51f28fd5066e5` |
| libInfraUsbCmn.so | 242 | `ee813cf882deb556` |
| libInfraUsbHostStorage.so | 243 | `58675a70aeed2d27` |
| libosal_uipc.so | 324 | `09ebf5980237fc47` |

交叉依据：`model_settings`、`string_xrefs`、`calls_xrefs`、`rtti_slots`、`relocations`、`symbols/plt` 及 ELF 指令和表项。地址仅用于复核。未联网、未接机、未部署、未执行原厂入口。尚无证据证明 Pilot 能独占这些队列、在启动途中可靠中止或在失败后恢复全部网络/Host 状态。
