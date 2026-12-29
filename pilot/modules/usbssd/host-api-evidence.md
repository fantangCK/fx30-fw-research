# FX30 6.01：Pilot 能否独立请求 USB Host、旁听存储绑定？

2026-12-29 · 离线静态核对。**当前未找到可交给 Pilot 模块、又不占用原厂消费者的 Host 存储控制 API。** 现有模块可做不取消息的状态采样。原厂确有多目标的 Hotplug 状态广播，但它既不是 Pilot 订阅服务，也不是本次请求的绑定回执。即使使用独立目标，发送方仍可能被拖住。

## 模块实际能用什么

| 入口 | 核对结果 |
|---|---|
| [PilotApi ABI 2](../../upstream/patch/pilot.h) 与 [实际填表](../../upstream/patch/pilot_api.c) | `pilot.h:42–49,140–167`、`pilot_api.c:63–85,146–153`：时间、日志、模块目录和文件、appFw 内存、CP 内存。没有 UFW 请求、独立队列、Hotplug 注册、绑定查询或事件转发。`cp_mem` 的异步回调是本次内存操作完成。`pilot_memory.c:22–74` 的读取还要求可选功能已启用、长度不超过 4096、范围落在 appFw 的可读 `PT_LOAD`；不能据此读取 libObj 的堆对象。 |
| [PilotSdk](../../upstream/sdk/pilot_sdk.h) 与监听器 | `PilotSdk` 包装配置及 CP 内存服务。`pilot_general_hook.h` 的 listener 是静态照片编码事件，`pilot_pm_hook.h` 是挂起/恢复；`pilot_target_select.h` 当前选择 A6700 FW 2.00，不能直接推定 FX30 适用。`modules/menu_ui/pilot_ui_registry.h:194` 的 `register_observer` 参数是语言和描述变化，不是设备事件。 |
| [FX30 模块构建](../common/build.sh) 与 [USBSSD 入口](pilot_usbssd.c) | `common/build.sh:29–34,51–58` 使用固定上游的 `patch`、`modules/menu_ui` 头和 `--no-undefined`，USBSSD 没有链接原厂 UFW 服务。模块注册的是菜单项。`dl_iterate_phdr` 能观察已加载对象，不授予该对象的调用权限或线程所有权。 |
| **可复用的只读观察** | `pilot_usbssd.c:45–80` 的 `usbssd_pass/sample` 用前后角色读数及双次快照检查变化；[菜单](usbssd_menu.inc) 区分库映射与磁盘状态，[Fsys 检查](usbssd_fsys.inc) 只读已加载表作否决。它们不从原厂队列取包；不是原子快照，可能错过短连接。离线 [dmesg 时间线](../../tools/usb_host_timeline.py) 可补内核时序，不能补 UFW 回执。 |

本地另有 [fan/upm_read.h](../fan/upm_read.h) 的 UPM 查询自有回复队列，以及 [common/cp_uipc_tx.h](../common/cp_uipc_tx.h) 的 CP 发送器。两者用动态解析的 OSAL，**不是 SDK 的通用请求服务**；前者的设备协议和队列类型不能外推到 Hotplug。上游 Canvas/Sigma 的输入接收钩子也不是独立订阅者。没有复用这些路径。

## 消息实际送给谁

以下地址为原件 ELF VA（十六进制），不是运行时地址。按 [Hotplug 取证](hotplug-evidence.md) 的状态表，复核了以下分流：

| 证据 | 接收方与限制 |
|---|---|
| 同步受理与启停完成 | `libObj 1baf24–1baf80,1bb238–1bb240` 的同步回复与投递原命令分开。`1bb9a8–1bb9e4,1bba7c–1bba90` 对启动 `0x81002` 保存目标到 `+0x2f8`、清 `+0x2f4`；停止 `0x81003` 反过来。`1b73a0–1b7430`、`1b7a7c–1b7af8` 取非零目标，用 `SendEvt` 定向返回 `0x91002/0x91003` 及结果 `0x1000`。这里是两个互清字段，不是每个调用者一条的凭据表；不能假定并发请求各自可追踪。 |
| 绑定与解绑完成 | `libInfraUsbHostStorage` 的 `SendBindCmpToHotplug` / `SendUnbindCmpToHotplug` 在 `403c/419c` 构造 `0x91400/0x91401`，`4138/4210 → 4038 → SendEvt`。这是 **HostStorage 给 Hotplug** 的消息，不是给模块的订阅入口。`libObj 1b71c4–1b7284` 对绑定结果及附带参数另作检查。从原队列收取会竞争原厂消息，不能当作读取副本。 |
| Hotplug 多目标广播 | `libObj 1bb07c → 1b9b0c` 对队列做 `osal_stat_msgq`、查重、挂链，`1bb12c → 1b9bf8` 摘链。`1b7368–1b7374` 将 `+0x18` 链表交给 `BroadCastEvt`。这是 `0x6101` 下 `0x1000/0x1001` 的广播目标注册/注销；是静态上能区分多个接收目标的候选，**不需要从现有消费者取包，但会改变原厂注册表**。 |
| 广播里的识别结果 | 启动广播 `0xa3000` 的 `0x1002=1` 与 `1b87f8` 绑定成功分支的 `=5` 不同。`1b8818–1b8868` 另加常量 `0x1105=1`；`1b8874–1b890c` 检查嵌套信息并加入 `0x1005` 参数，`1b8918 → 1b732c` 广播。没看到把发起者的唯一请求标识复制成顶层字段；也未证明嵌套信息可关联独立租约。值 5 是识别状态，不是模块所有权、挂载或写权限。 |
| 按功能通知 | `libObj 1b864c–1b8710` 对 `0x1005` **命令**按功能索引写固定记录，含单个目标字段，不是向同一槽追加监听器。与上行同号的**参数**无关。注册不设置激活位；缺省索引与显式 0 的差别见 [槽 0 证据](hotplug-evidence.md)。未证实槽 0 空闲或可由 Pilot 持有，不能覆盖、清空或代其他消费者释放。 |

## 为什么独立队列仍不等于安全旁听

- **广播是同步串行的。** `libObj 1b7360–1b739c` 在 `+0x34` 信号量保护下广播，之后才 `osal_sig_sem`；`1b6e4c–1b6e78` 等待参数为 `-1`，失败回环。注册和注销 `1b9b68/1b9c14` 也取同一信号量。`libUsbControl` 的 `UFW::MsgSender::BroadCastEvt`（`bd04–bd58`）逐项改目标、调用 `SendEvt`、恢复原目标。`SendEvt` 在 `bca0–bcc0` 分配失败时睡眠重试，`bcdc` 调 `osal_snd_sync_msg`。因此新目标即便不抢包，也不能保证不阻塞其他目标；未证实回调内注销安全。
- **通用 UFW 传输不是有界订阅。** `libObj` 和 `libInfraUsbHostStorage` 均 `NEEDED libUsbControl.so`，两者的 `SendCmd/SendEvt` 为 `UND`，定义见 `libUsbControl`。`SendCmd ba20–ba6c` 传的是含对象指针的信封，不是可直接复制的固定 USB 报文。`SendAsyncCmdAndWaitCmp babc–bc04` 有动态 ID、同步回调注册、接收及清理；默认等待分支 `bb88 → RcvMsg bf5c` 在 `bfa4–bfa8` 以 `-1` 调 `osal_rcv_msg_tmo`。`PostMsg be9c–bf04` 还涉及消息拷贝构造、重试分配与再投递。仅有这些导出不能承诺超时、取消、回调排空或对象寿命。
- **同名注册不能互换。** `libMWF` 的 `ObjActiveBase::RegistEventHandler 3541c → EventReceiver::SetEventHandler 248b0` 在锁内对 `+0x58` 单次存指针（`248d4`），不是向已有 receiver 追加观察者。`libUsbControl::regNotifyTarget/unRegNotifyTarget 16a7c/16b44` 另有自己的列表，不是 Hotplug 绑定回包表。`libosal_uipc` 的 `osal_reg_sync_msg_queue_cb 5b88`、`osal_reg_msg_queue_cb 6b78`、`osal_set_msgq_broadcast_mode 6e58` 是队列机制；改变队列模式不是被动订阅。`libusb_hotplug_register_callback` 也没有原厂功能槽或绑定语义。

## 看似公共的 Host 入口

- **appFw 的名称不是导出。** 此版 `appFw.so` 已定义的 `GLOBAL/WEAK DEFAULT` 动态符号只见 `Application_System_Init`。`start_usb_host` / `stop_usb_host` 名称指针重定位在 `4aaba48/4aabf10`（指针字段位置，非记录首址），模型包装 `2854f7c–2854fa8 / 2856900–285692c` 可见 `0x1794/0x1797`。这些是模型内部记录，不是公开的发命令函数。`sequence_start_usb_host::run 2db259c–2db2684` 的两条正常分支分别经 `2ddd384/2ddd344` 到 Ethernet 的注册/启动、经 `2ddd484/2ddd444` 到 Tethering 的注册/启动；包装内字符串见 `2e82ae8/2e82a3c` 和 `2e82dac/2e82d08`。未见第三条存储启动分支。模型选择值与 Hotplug 功能索引不是同一枚举。
- **导出的原厂内部方法有既定所有者。** `libObj` 的 `Hotplug_*` 只见 Init、Resume、Suspend、Exit。`libInfraAdjMedia` 的 `IAM_StartUsbHost/IAM_StopUsbHost` 是调整命令；网络库用网络功能；`libmpr` 的 `USBHostEntry/Exit` 是返回 0 的桩。`libUsbControl` 的 `UsbIfWrapper::StartHost/StopHost` 和 `libInfraUsbCmn` 的 `usbif_register_host/unregister_host` 位于下层，不能替代服务装载、资源、槽激活和配对释放。`usbhmscif_init` 已有原厂回调所有者。`libusbcmd` 的 `usbcmd_send/receive` 和 `UsbCmd_ExtCmdSvcWrap` 也未发现与存储会话关联的公共命令契约。见 [角色链](role-evidence.md) 与 [MSC 回调](mcmn-evidence.md)。

**旧版结论（0.5.0 已删除此路线）。** 旧会话策略 的 `lease/slot0_verified` 是本地约束，不是已发现的 Sony 字段；旧 LAB 非 fixture 的 `host_backend` 为 `NULL`。要改变判定，仍缺有明确归属的零售存储申请方、不会改写已有目标的独立投递契约、能排除旧广播和其他请求的绑定关联，以及超时、注销排空和仅释放自身功能的证据。不能用固定时间窗、库已映射或 USB-LAN 闪亮日志代替。

### 样本与复核边界

本仓库 `9760f5a` 加当前工作树；上游 gitlink 与检出均为 `827b900199ba74097aa2d82a7f40c52d79c9abd2`。核对 SDK、patch、UI 和本地模块源码；对 `qemu/output/dbg15/` 非符号链接的 601 个 AArch64 ELF64 小端文件筛查，480 个动态符号表，按 Hotplug、USB Host、HostStorage、USB 注册/通知等名称找候选，再核对依赖、重定位和关键 AArch64 分支。计数按文件，不按内容去重。主库哈希见上述两份取证；补充 SHA-256：

- `libosal_uipc.so`：`09ebf5980237fc473077dc844763dcb00cba423f431646e3be7c0ca49ea70ff3`
- `libusbcmd.so`：`17763f7d9bba369fc7ef6f5935ff1b15c5e8da9e180f291d920f284618a2d787`

不排除隐藏符号、通用分派、间接表或其他固件的入口。没有运行目标 ELF、调用原厂接口、连机、联网或测试运行时符号可见性。
