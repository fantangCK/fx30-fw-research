# FX30 USB-C 外录（USB SSD）移植状态

## 0.6.0｜原厂 USB-LAN 供电窗口 + 菜单只读诊断，未部署

[机身操作及结果表](../modules/usbssd/README.md) · [独立菜单动作](../modules/usbssd/usbssd_lan_menu.inc)。普通版默认关闭；在已设置机身 sysroot 的 WSL 环境用 `PILOT_USBSSD_LAN_RO=1 bash pilot/modules/usbssd/build.sh "$OUT/pilot_usbssd.so"` 构建，OUT 必须是新分配的目录。测试件 `pilot/local/modules/usbssd/results/lan_ro_v0_6_0/run_001/`。不得将临时 MOD 放入启动包。部署前需另核对当前卡包、备份并按实际内容重建总清单，回退用原包和配套清单。

核对 `firmware/device/fx30_601/files.tsv`：`/bin/busybox` 与 `/usr/bin/usb_insmod.sh` 哈希与 stock 一致。该脚本只加载 8 个内核模块，快照的 `/bin` 未见独立供电命令。未把驱动重载、挂载或 PORT1 高作为上电控制。`python3 -B pilot/tools/usb_offline.py --snapshot` 在 Linux/WSL 只读校验两份工具及五份 ELF，运行七组 ASan/UBSan 测试，不执行机身工具。

先前 `modules/usbssd/research/usb_lan/v0_5_8/run_001/session/run_003/result/trace.txt` 显示原厂 LAN 无网络链路时 AP 六元组全零且 Host 和磁盘已出现，旧门控报 `not_lan`，实际读取 0 扇区。本版接受这一观测组合，但仍要求电源、仲裁、磁盘、待机和占用检查全部通过。机身读取、独立供电和外录均待验证，不能把该记录或模拟通过视为真机成功。

## 0.5.9｜离线候选，未部署

新增[原厂存储占用检查](../modules/usbssd/role-evidence.md#host-storage-059)和[快照回归入口](../tools/usb_offline.py)。菜单不把 PORT1 高电平当作可用供电，不把相互矛盾的角色报成 Sink。编译结果在 `pilot/local/modules/usbssd/results/offline_v0_5_9/run_001/`；`pilot_usbssd.so` 是菜单，另两份为独立诊断件，不入启动包。未进行新实机操作，仍未证实 Pilot 已成功读盘、独立供电或可外录。

下文的旧路径按采集时原文保留。查找历史文件请使用 `pilot/local/archive/migration/usbssd_mapping.tsv`，机身快照现位于 `pilot/local/firmware/device/fx30_601/`。新研究数据用 `local_paths.experiment_dir('usbssd', 'host_detection')` 分配，不复用旧采集脚本。

## 0.5.8.1｜2026-12-30 连接失败窗口复核

用户完成一次完整的原厂 USB-LAN 操作：Host/Source 已启动，Fanxiang PS1008 被内核识别为 `sda`，容量为 2,000,409,264 个 512-byte sector，`sda1/sda2` 均出现；取消后 Host 退出、设备断开，随后仍出现 `Synchronize Cache(10) failed`。因此确认 **USB-LAN 上电与枚举成立**，但仍不能把取消动作当安全弹出。

临时只读探针回收结果：6 条状态记录中，Source/Host/双级 `A/A`/设备几何在盘出现时成立；但原厂“连接失败”画面对应 AP 六元组为 `0/0/0/0/0/0`，旧门控误把该“无网络链接但 USB-LAN 资源仍在”的状态判成 `not_lan`，所以本次没有发起任何扇区读取，不能报告 exFAT 成功或失败。探针已定向卸载，退出后 AP/CP 回到待机、PORT1 双低、`auto/auto`、无磁盘。

已修正：全零六元组表示 **原厂 Host 正在运行、Ethernet 已选、网络 OFF**，而非 AP 空闲。只接受该实测窗口，且继续要求 Host/Source、PS1008 身份、独占、未挂载、文件系统无绑定和稳定窗口；网络启动、连接、停止或 tether 状态仍拒绝。历史 0.5.8c 候选 `usb_lan_session.so` 的 SHA-256 为 `47cd1d3fb8c29218632c75a0328a93b577d823f4cfb17ce7a2de88b634b4c76e`。该版本未完成真机读盘验证。

## 0.5.8｜原厂 USB-LAN 上电、PS1008 只读元数据测试（非外录）

[原厂网络启停](../modules/usbssd/lan-entry-evidence.md)和[驱动策略](../modules/usbssd/port-policy-evidence.md)分开核查。FX30 的上电路径包含原厂网络资源、Hotplug 端口策略和 UsbControl Host，不是单独唤醒 DWC3。Type 7 下 5000/900 可由驱动直接构造，不是实测负载或 PD 限流回执。仅原厂菜单发起和结束会话；不复制角色命令，不改 AP/CP，不写 SSD。

[临时调试模块](../tools/usb_lan_session.c)和[测试说明](../modules/usbssd/README.md)：AArch64、GLIBC_2.17、NODELETE，43,504 B，SHA-256 `ea219053521e4bba18598a5dc6564e1520826d42a135544607762c02c9a9634b`。本地 ASan/UBSan 下 LAN、exFAT（136 项）、端口缓存、监听线程、菜单与照片回归通过。启动包 `5CA050CD8B6FBC3E` 仍使用 0.5.7；SDB `trial` 通过并卸载，两条空闲样本，无磁盘 I/O。正式读盘须另外核对同一启动的结果、返回的 `read` 状态和退出后内核日志。菜单候选 0.5.8 未替换，不依赖其部署即可做临时短测。

## 0.5.7｜SDB 已更新，重启加载通过

[AP 六字段与内核证据](../modules/usbssd/role-evidence.md#ap-host)确认原厂 `usb_host_running=0` 表示正在运行。菜单增加原厂 LAN、共享网络和停止中的检查，独立诊断探针可同时核对 AP 和原厂端口缓存。`sequence_start_bus_power` 与 `usb_otgcore_set_vbus` 均不能当作已验证的 SSD 供电开关。[真机基线](../modules/usbssd/role-evidence.md#ap-idle-057)已完成：更新前机身为 0.5.4，独立探针两次读到 `1,2,0,0,0,0`，Host 关闭、无供电合约或 USB 磁盘。更新后用户确认 PS1008 直连、灯灭，另一次开机的两次采样仍未见 Host 或供电合约。`USB Disk Status` 仅观察，不启动供电。主动 Source、原生卡槽接管及录像仍未完成。

无线 SDB 先备份当前 `B595FB4583B23024` 的 22 项，按这份实机清单只更换 `pilot_usbssd.so` 和 `SHA256SUMS` 中对应的一行。全包回读后，读启动日志时连接超时；重新连接时 boot ID 已变化，原因未确定，部署脚本没有发送重启命令。新一轮启动 `05182C9EC0952EB6` 已 `COMPLETE`，16 项均初始化成功，USB 为 14/16、12 个菜单项。重启后再核 22 项均一致，AP 待机、CP 空闲，未见 USB 磁盘。恢复须使用此次备份的 0.5.4 模块与配套清单，先核对其他文件未变化，不使用早期 G 盘整包覆盖。

## 0.5.6｜只读诊断候选，未部署

G 盘原版 0.5.4 的 22 项已备份并回读一致。新候选复用 `System Diagnostics → USB Disk Status`，按当前状态进行最多 60 秒的被动观察，或对已有独立 Linux 挂载校验指定文件。见[结果含义、测试文件与恢复](../modules/usbssd/README.md)。原厂供电记录、内核累计读数和实际读取文件是三个不同结果。**不主动供电，不自动挂载，不开放外录。** 尚缺 FX30 独占端口及恢复后端、原厂媒体槽代理及安全弹出验证。

## 0.5.5｜PS1008 原厂供电对照完成，本地候选未部署

[第三次对照](../modules/usbssd/role-evidence.md#lan-source-055)在机身 0.5.4 取得 12 条读数：原厂 USB-LAN 期间四个采样点均为 DFP/Source、5000 mV / 900 mA；Host 退出后仍有一条 Source 缓存。内核识别 PS1008 和两个分区，但断开后报缓存同步失败。**不能将 USB-LAN 取消当安全弹出。** [0.5.5 本地代码](../modules/usbssd/README.md)增加英文诊断、恢复复核和停止 Host 前的同步关闭回执；[CP 索引](../modules/usbssd/rec-evidence.md)显示两组录像帧计数是副本，并不证明落盘。未实现独立供电或外录。

下一轮仅在用户通知开机后重新确认启动、机型、卡包、AP/CP 待机及端口基线。无需重复原厂 LAN 对照。未取得可恢复的现场策略与独占前，不申请角色、挂载或写盘。

## 0.5.4｜重启验收：启动与整包通过，未观察到 Host

机身启动 ID 已变化（PID 仍为 520）。运行 `A61F152C36AFD648`，16/16 初始化成功，USB 模块第 14、12 项注册，22 项卡包回读一致。首次检查尚未绘制；同一启动稍后已读到 `FX30_LIST_7 rows=7`。AP 待机、CP 两次空闲，`USB_HOST=0 USB=1`、双级休眠、PORT1 双低；内核只见 `usb-storage` 驱动注册，未见 Host 初始化或磁盘枚举。

用户确认取出了两张机内卡；该时段 `nvme0n1` 容量从 256060514304 变 0，`mmcb`、`nvme0n1` 均不再列出。这不是外接 SSD 的容量变化，也不能当作节能故障。同一启动两卡恢复后，SDB `sd:/pilot` 仍返回空，但 Fsys 当前映射为槽 1 `C:`、槽 2 `D:`，`C:/pilot` 22 项全部回读一致。不可跨热插拔沿用盘符。见[读数与临时观察器](../modules/usbssd/role-evidence.md#trace-054)。私有记录 `pilot/local/sdb-usbssd-054-20261230-030254-ynzxsv07/reboot-ib2izyig/`。

## 0.5.4｜SSD 直连接口对照与 SDB 更新，待重启

用户确认充电完成并将 SSD 接回机身。新启动 PID 520，[候选回调实测](../modules/usbssd/role-evidence.md#ssd-054) `Dev S/S Auto P1:0`，无 Host、无枚举。重新备份并检查 22 个文件后仅替换 `pilot_usbssd.so` 和 `SHA256SUMS`，逐个回读及 22 项整包复核通过。卡上包 `A61F152C36AFD648`，运行仍为 `632E7DF7CEEE961B`；未重启。下一次需核对新包完成标志、16 个模块初始化、USB 的 12 个选项和七行菜单。未安装供电监督进程，未启动 USB-LAN、挂载或写 SSD。

## 0.5.4｜充电状态通过 SDB 单次验证，未替换机身启动包

- [真机充电对照](../modules/usbssd/role-evidence.md#sink-054)：未接 SSD。候选菜单回调在相机 RAM 中返回 `Sink 9000mV 3000mA`、`External power` 和 `OFF: No SSD daemon`。机身低电，仅读回备份并校验 22 项。原包 `632E7DF7CEEE961B`，本地候选 `A61F152C36AFD648` 仅变更 USB 客户端和校验表。后续替换前必须重新核对机身运行包、卡上文件、电量及待机，不能以备份时状态授权写入。
- [独立供电测试](../modules/usbssd/README.md)仅在监督核心，不随菜单启动。申请、等待、取消、撤销及最终状态检查使用模拟端口；尚无实机独立 Source 或恢复结果。AArch64 / GLIBC 2.17，客户端 SHA-256 `e8a1df55d4d00202384f2956b6dc127631391569982aa6133fcb08ed582705c3`；静态库 `5043c40017b50104e1440fe6049cc8bac59341fe3529220e6b230b506016d94e`。外录仍 OFF。

## 0.5.3｜PS1008 电脑端实盘验证通过，外录仍 OFF

[只读核验](../modules/usbssd/role-evidence.md#ps1008-gpt)确认 GPT：第一分区为微软保留区，第二分区为 exFAT（LBA 32768 起，2,000,375,808 扇区，256 KiB 簇）。Windows 上的 `G:` 是 SSD，不是部署卡。新[受限 GPT 检查](../modules/usbssd/usbssd_exfat.h)已用相同 C 探卷逻辑在实盘只读验证两次，每次 104 个扇区。未改盘，未部署或重启相机。无需为此重分区。

监督核心新增 GPT 分支，更新后 AArch64 / GLIBC 2.17 静态库 SHA-256 `6bc19f877197a4bb810a68a670c27d5207ec6b4133b04b446632e746df8fcf9c`，此变更不在客户端 `.so`。136 项探卷检查、定向 ASan/UBSan、模拟回执与越界写拒绝通过。独立 Type-C 申请、恢复、机身原厂同卷挂载及录制仍未验收。下文按历次测试记录保留当时结论。

## 0.5.3｜本地修正 Host 判断；机身仍为 0.5.2

[第二次 USB-LAN 对照](../modules/usbssd/role-evidence.md#ps1008-lan2)：用户确认取消前灯持续亮，取消后灭。Host 持续 **72.231699 秒**，8 组磁盘快照均为 `152d:0583` 所在总线与相同双分区。PORT1 先高再出现 Host，取消后 Host 先退出、PORT1 后低、控制器稍后休眠。机身回到待机。两次窗口不支持固定 30 秒超时。SSD 报告的容量及分区大小不能证明 exFAT；第二分区从 LBA 32768 开始，不可假定第一分区就是录像卷。

[本地代码](../modules/usbssd/README.md)修正了原厂 Host 期间两位 extcon 同为 1 的误判，并为独立监督模拟增加 `auto/on` 组合。AArch64 / GLIBC 2.17，客户端 SHA-256 `8be9b1281efd8a2bb3684e9c8dd671b98fd8324e9fc68190a781dc8ebcbcbfad`；监督静态库 `36e673db9d72f6d2251203556bc81eef019d576d27951d75ba8f7277172bf39c`。Pilot 主机回归、定向 ASan/UBSan、92 项 exFAT 和 45 项 Python 测试通过。未部署，不启动、不接管 USB-LAN，未写 SSD。下一步需核对实盘分区类型和文件系统，独立端口申请及可验证恢复仍未接通。

## 0.5.2｜原厂 USB-LAN 实机对照：已识别 Fanxiang PS1008，未放行外录

[同一启动的实机时间线](../modules/usbssd/role-evidence.md#ps1008-lan)：用户确认型号为 Fanxiang PS1008，非 E61 验收。机身在原厂 USB-LAN 会话中识别到 SuperSpeedPlus、usb-storage、`sda`（1,024,209,543,168 字节）和 `sda1/sda2`。Host 持续 33.817361 秒。先有角色退出通知和 Host 退出，再有 USB 断开和缓存同步失败。用户确认停留在「连接失败」界面时灯仍亮，按取消后才熄灭。33.817 秒是本次会话时长，不是已证实的超时；上层停止回调仍待核实。事后回到待机、无盘。**原厂会话的识盘能力不等于 Pilot 能独立供电或挂载。** 双分区尚未核实分区表和文件系统，不能按大小或序号猜选，外录保持 OFF。

## 0.5.2｜当前机身与本地监督核心分开验收

机身运行 `632E7DF7CEEE961B`，只部署了客户端和 PM 诊断。已完成双级唤醒及恢复，未证实 E61 获得供电。后来另一个窗口读到 **Sink** 方向 9 V / 3 A 缓存，接线未核实；用户确认新启动是低电量换电池。换电池后确认 SSD 直连（当时未核对型号），缓存与 USB 功能仲裁计数为零，[原厂 CC 查询](../modules/usbssd/role-evidence.md#e61-cc) 返回 `0x00`（未报告逻辑连接）。这不是申请或恢复结果。见[原厂状态读数](../modules/usbssd/role-evidence.md#port-cache)。

本地[申请、独立回读与撤销](../modules/usbssd/README.md)已接入监督核心；原厂独占和可精确恢复的完整策略未接通，未发送角色请求、未开 Host 或写 SSD。旧实验步骤不要执行。

## 0.5.0｜新主线：A7M4 Method 19 架构（本地开发，未部署）

**不要按下方 0.4.x 的实验步骤操作。** 原 Hotplug/Host LAB 控制与视频直写接口已删除。见 [0.5.0 模块说明](../modules/usbssd/README.md)及 [A7M4 源码](../../reference/sony-a7m4-custom-firmware/native/usb-ssd-recording/)。此节记录切换主线时的状态，当前机身见上。

- Pilot 视频设置保留七行，提供开关、槽位和安全弹出。独立监督核心处理 Type-C → Host → 枚举 → exFAT → 原厂挂载回执。未接盘不接管，缺少回执不允许写；代理只路由目标槽，不从预录抓流。
- 主机临时镜像及模拟回执覆盖双槽读写、坏卷、错盘、断线、旧请求、忙锁、撤销失败和休眠；只读 exFAT 92 项。无相机、SDB、真实外盘或自动格式化。独立 AVC 测试只验证预录与实时交接。
- 当前产物为 Pilot 客户端和独立核心静态库。仍需核实并实现 FX30 端口控制及安全恢复，接入原厂媒体检测与块设备入口和真实挂载回执，完成独立服务启动。未接通前不要部署或用 USB-LAN、手动 DRD 切换代替。

## 旧版本与实机证据归档（以下不代表当前构建）

## 2026-12-29｜0.4.3 真机重启验证：H0/C1/G1，直连 SSD 未枚举

Wi-Fi SDB 只读确认 `PILOT_FUSE state=COMPLETE package=FEF9A8C7D23EDD93`，16/16 模块成功，USBSSD 第 14 项 `status=0 count=12`，`FX30_LIST_7 rows=7`。卡上 21 项及校验表与写后备份一致。本次启动日志 `00:00:40` 只有一次 Hotplug 操作，机身 `F00 H0C1G1 D0P0B0` 与同次日志 `USBSSD_HP H0C1G1 F00N00 D0P0B0R0Q0` 相符。**这是一次观察，不是 START 请求。** H0 初始、C1 停止，G1 仅表示收到过 USB 资源通知。没有激活功能、通知目标、设备信息、PD 消息、绑定请求、资源对象、等待队列或启停回复目标。不能反推 0.4.2 缺失的 H 值。

随后同次启动、**不同采样时刻**（PID 519，uptime 287.92–295.46 秒），AP STBY，`USB_HOST=0 USB=1`、UDC `not attached`、两级 PM `suspended`、PORT1 两处均为 0。可见 Hotplug、UsbControl、BusPower，未见 HostStorage 映射或线程、USB 总线设备、USB 盘或 sd 挂载。内核日志中的 `registered new interface driver usb-storage` 是驱动注册，不是发现磁盘。此时仍为从端角色，不能据此判断整个启动期间的供电过程或盘的文件系统。私有记录：`pilot/local/sdb-usbssd-043-20261229-232358-8_jx8cwv/boot-233610-7i2ju33o/{pilot-sample.txt,usb.json}`。

当前缺少能独立发起、确认归属并可靠退出的原厂存储会话，以及可验证的机身编码源。即便接入 LAB 测试提供方，以上从端读数也不满足 `USB_HOST=0 USB=0` 预检；不是本次按钮执行后被拒。保持外录阻断，不强切 DRD、不依赖 USB-LAN。

### 同日离线验证与 LAB 保护（未部署）

历史指令回放（脚本已删除） 已将原来模拟的启停回包换成原厂 UsbControl 状态表和动作生成的回包，并执行原厂 Hotplug 解码。正常完整退出、部分停止、启动失败、底层停止失败、回复目标缺失及人工错误事件均有断言。复现了 **C1 仍有旧掩码** 和 **返回成功却没再次启动底层** 两种情况，见[证据 §8](../modules/usbssd/hotplug-evidence.md)。机身这次未读控制器掩码，没有证据表明发生过这些异常。

只有 LAB 构建增加控制器掩码和待回复目标检查。普通版重建与机身 0.4.3 SHA-256 一致；LAB 为 AArch64、GLIBC 2.17，50304 字节，SHA-256 `f979ddf9409361de92137e45f005a5242f1ec80f47f55ed6175293e856fd56c0`。定向与 Pilot 主机回归、ASan/UBSan、冻结 SDK 菜单、Unicorn 双状态机和 FFmpeg 模拟 10 帧预录 + 10 帧实时解码比对通过。不代表已上机启动 Host 或录制。本轮未替换、重启、切换角色或写 SSD。

## 2026-12-29｜USBSSD 0.4.3 普通版 SDB 写卡记录（重启前）

原包 `80A5973D1093D264`，16/16 正常。仅替换 `pilot_usbssd.so` 和 `SHA256SUMS` 对应行。模块写入后立即回读一致；更新校验表前检测到媒体忙，随后 AP 非待机，保护检查暂停写入，未回写旧模块。恢复后复核了全部 22 个文件，确认只有模块更新；AP STBY、CP 两轮空闲、媒体稳定后仅补写校验表。最终重新下载并验证 21/21 项和校验表，其他文件逐字节未变。未重启、未请求 USB 角色或供电，未写 SSD。完成时 PID 519、STBY，仍运行旧包。

预期启动包 `FEF9A8C7D23EDD93`；重启和一次 Hotplug 采样已在上节核对。私有备份和回读：`pilot/local/sdb-usbssd-043-20261229-232358-8_jx8cwv/{before,after}`。回退仅在待机、媒体空闲且现场仍匹配 after 时恢复 before 中上述两项，回读校验并重启核对原包。

## 2026-12-29｜机身回报修正与 0.4.3 本地候选（写卡前）

机主更正后的实际回报为 `C1G1 F00N00 D0P0B0R0Q0`，**没有 H 字段，不采信先前示例中的 H0**。C1 为控制器 STOP，G1 只是资源通知缓存；未见功能激活、绑定请求或等待目标。原厂指令离线回放可构造 H0 和 H3（通知迟到）具有相同其余 Hotplug 字段；夹具没有模拟实体控制器的 C 值。不能从 C1/G1 反推 H、对外供电或资源所有权。SDB 后续采样 PID 519、uptime 227.29–229.11 秒仍为 `USB_HOST=0 USB=1`、UDC 未连接、PM 挂起、PORT1=0。过滤的内核日志见 `device init`、`usb-storage` 驱动注册，未见 Host 启动或磁盘枚举。私有记录：下节同一启动目录 `after-menu-231726.json`。

0.4.3 在本地缩短菜单字段并增加手动采样的完整 Pilot 日志，详见[显示说明](../modules/usbssd/README.md)。普通版 45400 字节，SHA-256 `026dfe477d8c5f99c40dd6737a510829a37d6434da2cbbcf7d3087124c4bd84e`。普通版与 LAB、ASan/UBSan、Pilot 主机回归、冻结 SDK 菜单、原厂指令回放及 AVC 互通测试通过。未部署、未写相机；实机仍是 0.4.2。

## 2026-12-29｜0.4.2 重启后真机验证：模块已加载，USB 尚未进入 Host

用户手动重启，Wi-Fi SDB 只读确认 `PILOT_FUSE state=COMPLETE package=80A5973D1093D264`，启动顺序与清单一致，16/16 成功。USBSSD 第 14 项 `status=0`、`count=12`，`FX30_LIST_7 rows=7`。卡上 21 项与校验表均与写后备份逐字节相同。启动日志中 `USB SSD Hotplug` 被点击 9 次；`PILOT_UI_OPT_ACT val` 是按键计数，不是返回的状态码，尚需机身显示值。

PID 519，uptime 76.86–83.83 秒，AP STBY，`USB_HOST=0 USB=1`、UDC `not attached`、两级 PM `suspended`、PORT1 两处 0。可见 Hotplug、UsbControl 和 BusPower 线程，未见 HostStorage 映射或线程、USB 总线设备、整盘或 sd 挂载。该结果不证明按键时刻的 H/C/G 状态。私有记录见 `pilot/local/sdb-usbssd-042-20261229-231112-r0fe8uv9/boot-231453-3ivcb9ui/{log.txt,usb.json}`。

## 2026-12-29｜0.4.2 写卡记录（重启前）

用户授权后确认 ILME-FX30、应用 PID 519，当前包 `1EC3B46242E2759A` 已完成启动，16/16 模块成功。写前复核 AP STBY、两次 CP 录像标志及计数为零、`mmcb` 和 `nvme0n1` 空闲、Host 未启动。已备份校验表及其 21 份文件，逐一复核前像，仅写卡上 `pilot_usbssd.so`（45360 字节，SHA-256 `4eaaaeecc84b4ab065b7c89e68539afff05b61926f44f59460a91f348ded104a`）及 `SHA256SUMS` 对应一行。两项即时回读一致，全量回读 21/21 与校验表一致，菜单、清单和其他模块未改。未重启、未切角色、未请求供电或写 SSD。写后 PID 519、STBY，运行的仍是原包。

下次应用完整启动时预期 `80A5973D1093D264`（由卡上字节计算，不是启动实证）。待核对 `COMPLETE`、16/16、USBSSD 注册 12 项，在「Pilot 设置 → 模块管理 → USB SSD → USB SSD Hotplug」按一次，记录英文码与同一时段的 SDB 角色。不要点 Arm 或启动 USB-LAN。私有备份与回读：`pilot/local/sdb-usbssd-042-20261229-231112-r0fe8uv9/{before,after}`。若需回退，在待机且媒体空闲、确认两项仍与 after 一致后恢复 before 中的同名两项，核对校验并重启验证原包。

## 2026-12-29｜SSD 直连：媒体缓存、Host 空成功与 0.4.2（写卡前）

**直连时仍是 USB 从设备，尚不能外录。** 本轮真机仅 Wi-Fi SDB 只读，未换卡上模块、未请求 Host 或供电、未重启，未写 AP/CP、Backup 或 SSD。最近核对的卡上模块仍是 `dd8e75a8…` 的 10 项版，不会显示下述新项目。

- **真机**：`usb_role_probe.py --media-cache`，PID 520，uptime 5415.17–5418.90 秒。`USB_HOST=0 USB=1`、UDC `not attached`、两级 PM `suspended`、PORT1 两处均 0，无 USB 总线设备、整盘或 sd 挂载。按 `idOffset=0…7` 的配置缓存（十六进制 ID : media_index）为 `1000:0 1010:1 1007:3 2000:3 3001:4 4000:2 4100:3 4400:3`。USB `0x2000` 存在，但 `media_index=3`，[该条 appFw 插拔回调](../modules/usbssd/media-mount-evidence.md) 会过滤这个索引。该字段不专属于 USB；缓存既不证明收到了插盘事件，也不能解释 Host 未启动的原因。不改三槽表。
- **指令回放，不是真机结论**：历史离线测试（脚本已删除） 在隔离模拟器中执行固定版 libObj 消息解码、原厂状态表、libUsbControl 的 UFW 单事件分派及 HostStorage 消息封装。资源通知缓存为 0 时实际进入 H3，迟到通知后重复启动仍在 H3，停止返回 H0；三次回复成功而下层 Host 调用为零。H2 在启动出错时也可能保留。设备和 PD 两种顺序均覆盖；只有显式存储槽触发本例的绑定，广播 5 还可能对应光驱。绑定失败会请求全掩码停止、广播 3，仍未退出 H2；模拟最终停止事件 `0x10` 后才验证释放。MWF 对象、异步队列、供电、资源、底层调用与回执是夹具，不证明真实设备可用。
- **下一步**：经授权并确认 STBY、媒体空闲后，备份并校验卡上原件和对应校验清单，仅更新普通版 USBSSD 及必要校验项。重载应用后确认注册 12 项，直连 SSD 点击 `Pilot 设置 → 模块管理 → USB SSD → USB SSD Hotplug`，记录[英文状态码](../modules/usbssd/README.md)，对照同一时段 SDB 角色读数。H/C 尚无真机样本。不要启动 USB-LAN、强制切换 DRD、手动挂载或试写。回退时恢复本次备份及对应校验项，重新加载后核对原哈希与 10 项注册。
- **构建**：普通版 45360 字节，SHA-256 `4eaaaeecc84b4ab065b7c89e68539afff05b61926f44f59460a91f348ded104a`，AArch64 / GLIBC_2.17。普通与 LAB、ASan/UBSan、Pilot 全量主机回归、冻结 SDK 菜单、原厂映像夹具和上述回放通过。模拟 AVC 预录 10 帧加实时 10 帧逐帧解码相同；仍缺可恢复的原厂存储客户端、稳定可写卷和相机实际编码源。

私有记录：`pilot/local/host-client/{media-cache.txt,all042.log,verify042.log}`、`pilot/local/usb-cp-20261229-205756/candidate-0.4.2/pilot_usbssd.so`。本轮未部署，无需机身回退。

## 2026-12-29｜相机从电脑改接 SSD：同进程对照与 0.4.1（未部署）

**本次直连未进入 Host，不能外录。** 连接对象由用户确认，设备型号未枚举，不据以认定是哪一块 SSD。Wi-Fi SDB `usb_role_probe.py --media-model` 各读一次，均 PID 520、`USB_HOST=0 USB=1`。无 HostStorage 映射、USB 总线条目、整盘、sd 挂载或 im.elf 的 sd 句柄。已过滤的内核日志仅见 3965.564864 `disconnect`、3965.584349 `gadget stopped`，截至 4478.56 秒未见后续 Host 启动记录。无切换、供电请求、重启、部署或写盘。

| 用户确认的接线 | uptime（秒） | UDC / 两级 PM | PORT1 两处 | Beets / vbus1 / vbus0 | 媒体 ID（十六进制）/ +852 来源 |
|---|---|---|---|---|---|
| 相机接电脑 | 3866.12–3869.57 | configured / active | 1、1 | 12 / 1 / 0 | 1000、1010、4000 / 0 |
| 相机直连 SSD | 4444.31–4447.46 | not attached / suspended | 0、0 | 13 / 2 / 0 | 1000、1010、4000 / 0 |

中断增量包含拔电脑线，不能归因于插 SSD。`PORT1` 是状态读数，不是电压表或供电方向。第三项由[冷启动按 SIMULATE 查询](../modules/usbssd/media-mount-evidence.md)；两个时点都不是历史 USBDEVICE 的 `0x2000`，不能把索引 2 改作 USB。未覆盖成功进入 Host 后的表变化。**下一个验证点是独立于网络的原厂存储会话请求、成功回执和可恢复释放**，不是改媒体表、格式化或重试强制切换。历史短亮样本在 [Host 时间线工具](../tools/usb_host_timeline.py) 中第 5 段为 1.383936 秒，第一次容量错误晚于退出 35.153 ms，不证明它导致退出。

0.4.1 普通版追加同盘原厂 Fsys 占用/未知拒写；LAB 以模拟提供方验证显式存储槽、回执归属、待机与换盘拒绝。无真机控制后端，仍无相机编码源。普通版 40544 字节，SHA-256 `ad1d53a5b7a88193273f8c6cf04abb8f7489ead56a234ec1fe4f1c7b1417cfc1`。AArch64 / GLIBC_2.17，普通与 LAB 主机 ASan/UBSan、Pilot 回归、冻结 SDK 菜单测试、原厂 Fsys 离线映像及 CP/appFw 指纹检查均通过；模拟预录 10 帧和实时 10 帧经 TS 逐帧解码一致，不是真机写盘证明。卡未改，无需回滚。

私有记录：`pilot/local/usb-cp-20261229-205756/` 的 `pc-model.txt`、`ssd-model-223719.txt`、`pc-ssd-events.txt`、`all041.log` 和 `candidate-0.4.1/pilot_usbssd.so`。

## 2026-12-29｜独立存储会话与 0.4.0 候选（未上机）

**仍不能 USB 直录。** 本次仅 Wi-Fi SDB 只读对照；未重启、替换、切角色、请求供电或写 AP/CP、Backup、SSD。不要用 USB-LAN 保活、重试直接 DRD 翻转或手工挂载。用户已完成下节 25p 实录，不需重复。

- **在线**：新进程 PID 520。复读卡上日志末个完整包 `1EC3B46242E2759A`，16/16 成功，USB 第 14；卡上 `pilot_usbssd.so` SHA-256 `dd8e75a897b21c88a8fd9e47f135d6b104a1d5d011095c412b67d08f7906b44f`，仍为 10 项版。早期 `PORT1=0 / UDC not attached / PM suspended`，后期 uptime 2470.79–2473.47 s `PORT1=1 / UDC configured / PM active`，均为 `USB_HOST=0 USB=1`，无 USB 总线、整盘或 Linux sd 挂载。不能判断是否接盘及供电方向。MediaCommon、Fsys、MediaMount 映射不代表 HostStorage 已加载或卷有效。块类型只见 ext2、squashfs、vfat、fuseblk，未见可供当前 POSIX 后端直接使用的 exfat/ext4。
- **原厂**：[Host 识别与释放](../modules/usbssd/hotplug-evidence.md) 区分启动与存储识别完成。历史 [USBDEVICE 记录](../modules/usbssd/media-mount-evidence.md) 含 `/dev/sda` 的挂载属性，原厂 [SCSI 分支](../modules/usbssd/mcmn-evidence.md) 和 [PrFILE 卷](../modules/usbssd/fsys-drive-evidence.md) 有静态证据；不是本次挂载。仍缺零售模式独立会话的申请与释放、有效可写卷及 [不抢原厂消费者的编码源](../modules/usbssd/mpr-evidence.md)。
- **本地候选**：普通版 11 项，保留旧索引及 7 行菜单。`USB SSD Arm` 只授权已验证会话的下一次录像，不启动 REC；未接源为 `No video source`。目录、文件系统、容量、同盘原始句柄、热拔和 AP/CP 任一验证失败均不继续写。普通版 40368 字节，SHA-256 `72b44d6f74b90716e103b3c6ef6926584a28fd574486ae4a7420cdfc1d0d9de9`。未启用 Host LAB 或接入原厂控制后端。
- **验证**：AArch64 / GLIBC_2.17，普通与 LAB 的主机 ASan/UBSan、Pilot 主机测试、冻结 SDK 菜单构建验证、原版 CP 指令与 appFw getter 检查。FFmpeg 模拟 AVC 预录 10 帧与实时 10 帧经 TS 和单次授权写入后逐帧解码一致；目标为主机临时目录，非机身编码或实盘吞吐测试。`--storage` 已实测无盘分支及 BusyBox 链接/几何读取能力，USB 盘分支和[原厂卷对照](../tools/usb_fsys_volume.md)仍仅 fixture。
- **私有记录**：`pilot/local/usb-cp-20261229-205756/` 下 `storage-final.txt`、`boot-recheck.txt`、`link-cap.txt`、`candidate/pilot_usbssd.so`。卡未改，无回退动作。后续仍需先验证[分层条件](../modules/usbssd/role-evidence.md)，不能仅因菜单出现而启动录制。

## 2026-12-29｜SDB 在线 CP 待机与机内录像对照

新包 `1EC3B46242E2759A` 启动 16/16，USBSSD 模块哈希与上次事故包相同。六处 CP 录像相关指令通过比对；待机时 AP 四组均为 `[0,0,1,1]`，CP 起停标志、候选计数两次全零。未见 USB Host 或磁盘，**外录仍阻断**。机内录像时 AP 四组均为 `[1,1,1,0]`（卡槽 2），CP `+0x6d` 为 1，`+0x90` 从 451 增至 477。停录后 AP 恢复 STBY，`+0x6d` 回到 0，`+0x90` 与 `+0x98` 两次均为 2388。用户确认 25p、机内回放约 1 分 35–36 秒，与计数折算的 95.52 秒一致（秒级对照，未逐帧核验）。计数保留并不表示仍在录制，两计数相等也不证明文件已封装完成。未取得编码包。

[CP 状态、原厂码流分片与验证步骤](../modules/usbssd/rec-evidence.md) · [只读采样工具](../tools/cp_rec_probe.py)。`libmpr` 的视频/音频读表函数存在改变消费者状态的分支，不能用原厂用户 ID 主动取流。本轮没有部署模块，也没有触发供电、切角色或写入。

## 2026-12-29｜原厂 USB-LAN 启停与卡死后的安全边界

**当前只做离线分析，外录仍阻断。** [原厂链路与反汇编证据](../modules/usbssd/role-evidence.md) 第 4 节记录了从 appFw 到内核的分支和样本。USB-LAN 是网络会话，不是一个可借来长期给 SSD 供电的开关。

1. 原厂网络序列先注册通知，再请求 Host。Hotplug 按需装载 HostStorage、请求 BusPower 端口策略、申请资源；UsbControl 按功能掩码管理底层 Host。端口策略回执不是 VBUS 输出确认。
2. 原厂服务管理 USB 子设备 runtime PM、事件和 Host 对象；内核 OTG 检查模式、设置端口和 PHY，再切换数据角色并轮询控制器。单独翻转 extcon 跳过这些管理步骤。`host started (lc=22)` 中的 `lc` 是轮询计数，不是电流。
3. USB-LAN 识别表有两组网卡 ID。不匹配或缺字段会向上报告 USB 网卡连接失败；已经追到 `MODEL_USB_ETHER_CONNECTION_CONNECT_FAIL`，尚未证明该事件必然触发 `StopHost`。另有独立的 VBUS 错误上报通道。历史 Fanxiang 窗口为 **先退 Host，后报容量读取失败**；不能凭此判定盘坏、过流或 LAN 主动断电。
4. 后一次卡死是独立事件：G 卡包 `C0C9A79C4ABB12A6` 的 16/16 模块初始化成功。直接翻转请求超时，随后 Wi-Fi SDB 会话重置，没有完成回执、事后角色读回或内核堆栈。不能确定卡死位置，也不能归因于插盘本身。私有记录 `pilot/local/usb-incident-C0C9A79C4ABB12A6-p4g8pqgl/report.md`。

下一步只追失败事件的接收者、实际停机请求及独立存储会话的资源归属。不复试直接角色翻转、强制供电或用 LAN 保活。即使 Host 稳定，仍须核实同一 USB 盘、非零容量、可识别文件系统、可读写挂载、目标身份与录制源，方可开放外录。以下各包按各自记录解读，不是当前部署指令。

## 2026-12-29｜用户确认已拔盘，Wi-Fi SDB 只读基线

本次 `839E4D3FCAACF1C9`（PID 519）与上次 `A021B824F2FADA7A`（PID 520）不是同一轮开机，不跨轮计算中断增量。两次 16/16 初始化、21/21 文件对本机清单校验通过，包指纹与启动日志一致。两次仅 `pilot_menu_ui.so` 内容不同；USB 模块均为 `d77c85f51589…`，注册 9 项，日志有 `FX30_LIST_7`。`pilot_usb_storage.so` 仍在卡内，未在启动清单中。不要用旧的 13 模块候选覆盖当前配置。

本轮 STBY，176.02–184.40 秒四次均为 `USB_HOST=0 USB=1`、UDC `not attached`、PORT1 两处均 0、控制器与父设备均 suspended，Beets/vbus1/vbus0 为 4/0/0，未见 USB 总线设备、sdX 或 HostStorage 库映射。一次线程采样见 `Hotplug`，未见 `UsbHostStorage`。205.49 秒过滤内核日志未见 Host 启停或 MSC 枚举。空口由用户确认，不由上述读数推断。未切换角色、改卡或重启。私有证据 `local/opd-only/usb-merge-63ba35fc/{inspect-pqimp1b0,unplugged-63tty7km}/`。

**同一轮直连对照（未开启 USB-LAN，用户确认已接、灯不亮）**：421.58、424.66、427.48、430.31 秒，PID 519、STBY，`modules.json` 与 `pilot_usbssd.so` 哈希均与空口一致。与前四次空口读数相比，角色、UDC、PORT1、PM、总线、磁盘和库映射均无变化；两次线程快照相同（Hotplug TID 651，未见 UsbHostStorage）。Beets/vbus1/vbus0 仍为 4/0/0，增量均为 0。432.62 秒读取过滤后的内核日志，空口基线后未见 Host 启动、MSC 枚举或新 Type-C 事件。当前只读诊断无法区分空口和这种直连状态；不能把 `not attached` 或 PORT1=0 当作允许切角色的空口证明。没有电压测量，不能据此判定线材或供电故障。与下方 USB-LAN 短时枚举是不同实验。私有证据 `local/opd-only/usb-merge-63ba35fc/plugged-dark-6tjzw0mi/`。

**继续保持直连，用户确认 SDB 在线**：同一 PID 519、`839E4D3FCAACF1C9`，559.41、800.15 秒均为从设备角色、PORT1 两处均 0、Beets/vbus1/vbus0 仍为 4/0/0，未见 USB 外设或 sdX。802.62 秒过滤日志仍无 Host 启动。机上 `pilot_usbssd.so` 是普通 9 项版，无 Host LAB 控制。`usb_role_probe.py --services` 现在同时过滤 MediaConfig、MediaDetect、MediaMount；实机三库均映射，未见 UsbHostStorage 库。它们不是已经挂盘的证据。参见[磁盘回调与媒体表取证](../modules/usbssd/role-evidence.md)。私有取样 `local/opd-only/usb-merge-63ba35fc/connected-wtwff9uy/`。本次真机全程只读。

## 2026-12-29｜照片外存（本地，未部署）

「照片功能」单列照片外存。原卡优先，完成后由提供方提交完整原片，另存至经确认的 SSD 私有目录，不接管原厂媒体。已测模拟 USB 目录的分块复制、同名保护、掉线和同步失败。尚缺机身原片完成事件和稳定可写的实际 SSD，未实拍。详见[接口及限制](../modules/usbssd/README.md)。

## 2026-12-29｜USB 模块合并（已部署，设备行为待验证）

[卡 A 记录](menu-v3.md)：`A021B824F2FADA7A` 启动统一 USBSSD，注册 9 项。旧 USB Storage 保留在卡上但未加载。

该实机包的 `pilot_usbssd.so` 提供视频设置 7 项和系统诊断 2 项。实机后续包 `839E4D3FCAACF1C9` 的 MenuUI 将视频设置精简为「SSD 外录状态」一项，完整列表移到「Pilot 设置 → 模块管理 → USB SSD」，系统诊断两个摘要不变。旧 `pilot_usb_storage.so` 不再单独构建或注册；[升级说明和回退](../modules/usbssd/README.md)。以下双模块记录属于合并前的实机包。识别出存储接口但无整盘、整盘容量为零分别显示 `MSC, no block`、`No capacity`，不改变外录门控。菜单只按键采样，不保证捕捉到短暂枚举。

## 2026-12-29｜USB-LAN 原厂路径：首次捕获短时 USB 大容量存储枚举

用户确认此次短亮的盘是相机日志报告的 **Fanxiang PS1008**（SCSI revision 0214）。仅按本次自报信息归档，不据此断定前一组 E61 的硬件身份。机上包 `76B84695DAE24472`，PID 520。Wi-Fi SDB 事后只读取日志和快照，未调用 Pilot Host LAB，未写盘。

| 开机后秒数 | 事件 |
|---|---|
| 1838.748062 | DWC3 `host init`，xHCI 注册两条总线 |
| 1839.106998 | `usb 2-1` 检出 SuperSpeedPlus 外设；不是吞吐量测试 |
| 1839.138767 / 1839.210268 | usb-storage 识别 MSC，SCSI 0:0:0:0 报 Direct-Access Fanxiang PS1008 |
| 1840.131813 / 1840.131998 | DRD notifier 变为 0，Host 退出；本窗口 1.384 秒 |
| 1840.132258 / 1840.167151 | 外设断开，随后 `[sda] Read Capacity(10) failed`；后续 `Attached SCSI disk` 不证明盘仍可用 |
| 1868.36 / 1932.83 | `USB_HOST=0 USB=1`，无 USB 设备及 sdX；前一快照 HostStorage 库仍在，未见同名线程 |

共 5 段 Host 窗口，仅末段观察到非根存储外设。说明机身能够启动 Host 并识别这块盘；未证实稳定容量、分区、挂载、写入、持续供电或录制。**容量读失败发生在 Host 退出后**。不能把它当成退出原因，不能把模块映射当作服务持续工作。用户确认未手动取消，机身自行断开；尚未定位触发停止的请求方，不以网卡路径维持存储会话。私有证据 `local/opd-only/guard7-b3rvq_ds/usb-lan-blink-1798532654.{txt,jsonl}` 及同前缀 `-extra.txt`。

## 2026-12-29｜同一次开机：用户确认空口 → 双 Type-C 直连 SanDisk E61（灯不亮）→ 拔线

| 观察项 | 空口 | 接 E61 | 拔线后 |
|---|---|---| --- |
| im.elf PID / uptime（秒） | 520 / 26.51、28.61、44.74 | 520 / 133.36、135.48、154.15、179.66、285.03 | 520 / 358.79–596.70（分次采样） |
| extcon USB_HOST / USB | 0 / 1 | 0 / 1 | 0 / 1 |
| UDC state / current_speed | configured / full-speed | not attached / UNKNOWN | not attached / UNKNOWN |
| PORT1（latch、readouts） / orientation | 1、1 / 1 | 0、0 / 0 | 0、0 / 0 |
| 控制器及父设备 runtime PM | 未采 | 均为 auto / suspended | 均为 suspended |
| root hub、USB 外设、sdX | 未见 | 未见 | 未见 |

启动后 112.507–112.535 秒，内核先报 gadget disconnect、Type-C notifier、usbg_buspower 注销及释放，再报 `gadget stopped`。未观察到 host init。接盘后首次到末次采样相隔约 152 秒，仍未进入 Host。`USB=1` 不是 gadget 正在工作，`not attached` 不是物理空口，`PORT1=0` 不是电压测量。不能由现有证据判定供电方向、协商结果、线材或盘好坏，更不能用这些组合自动切角色。拔线后过滤日志中未见新事件，读数也没有恢复到开机初始状态。不能将 112 秒的断开事件认定为识别到 E61。私有证据 `local/opd-only/guard7-b3rvq_ds/{usb-empty-1798530813.txt,usb-e61-1798530920.txt,e61-events.txt,e61-final.txt}`。

拔线后新增只读工具 `python pilot/tools/usb_role_probe.py --count 3`（Wi-Fi SDB，使用环境变量 `SDB_TOKEN`）。按 `/proc/interrupts` CPU 列汇总，450.11–453.74 秒及 594.91、596.70 秒均为 `Beets=9 vbus1=2 vbus0=0`。初次接盘前未采中断，不能反推该次插拔是否触发中断。重接前后只比较同一次开机、计数未回退的差值；中断变化也不能证明供电或枚举。私有证据同目录 `usb-empty2-1798531146.txt`、`empty2-events.txt`、`empty2-irq.jsonl`、`empty2-check-*.jsonl`。解析测试：`python -m unittest pilot.tools.tests.test_usb_role_probe`。

**重接 E61，用户反馈灯不亮。** 同一开机 PID 520，拔线后 596.70 秒对照重接后 698.34、700.12、701.90 秒，Beets、vbus1、vbus0 增量均为 0。仍为 `USB_HOST=0 USB=1`、UDC `not attached`、父子控制器均 `suspended`，无 root hub、外设或 sdX。702.99 秒过滤日志最后一条仍是 112.534717 秒的 `gadget stopped`。未观察到这三路中断或枚举，不能据此断定 CC 无变化或 VBUS 无电。已做同线电脑对照，见下。私有证据同目录 `e61-replug-irq-1798531485.jsonl`、`e61-replug-events-1798531485.txt`。

**同线电脑对照**：用户反馈电脑正常识别 E61；不代表相机有相同的供电或角色策略。相机仍为 PID 520，701.90 → 794.77 秒之间 Beets 9→31、vbus1 2→4、vbus0 0→0。763.681–772.916 秒间出现 `device init`、`gadget started`、`connect done`、`disconnect`、`gadget stopped`，不是 Host。用户确认期间也曾将相机接电脑，符合这次短暂的从设备会话；不作为 E61 事件或上一次重接的证据。机上可见 `/usr/lib/libInfraUsbHostStorage.so`（31520 字节），`usb_storage`、`xhci_hcd` 已载入，但 795.83、954.75、957.40 秒的 im.elf 映射均未见该库。后两次使用 `python pilot/tools/usb_role_probe.py --services --count 2`，读取 maps 前后核对 PID，要求 `libIMDB.so` 锚点；映射不能证明初始化成功。私有证据同目录 `e61-pc-control-1798531582.txt`、`e61-pc-control-events-1798531582.txt`、`e61-services-1798531746.jsonl`。参见[原厂服务加载边界](../modules/usbssd/role-evidence.md)。

**原厂 Hotplug 对照基线**：同次开机 `python pilot/tools/usb_role_probe.py --threads`（隐含 `--services`，只允许单次，顺序读取，非原子）。1462.28 秒 PID 520，`libObj.so`、`libNetServiceEther.so`、USB 控制与供电库在；Hotplug TID 650、UsbControl 546/548/550、UsbControl_Port 547、UsbBusPower 545、BusPower 549；未见 HostStorage 库与 `UsbHostStorage` 线程。Beets/vbus1/vbus0=31/4/0，无 Host 或盘。私有证据同目录 `usb-lan-before-1798532252.jsonl`。原厂有线 LAN 分支与存储分支的参数不同，只用空口的原厂有线 LAN 连接开关验证共用的加载/退出过程，不以此设置外录目标。切前记录开关原值；禁止更改开机连接、IP 或网络偏好，遇断网提示取消，测完恢复开关原值。

**新本地包（未部署）** `hotplug-build/pilot_usbssd.so` SHA-256 `f19024809c03fa182161af9a2820210dd7ac9557d79ff9b4e7ff37c50ed7e430`：非 Host 时 Preflight 单独报告 HostStorage 的加载情况；不替代 Host 或写入判据。默认版和 LAB 版 AArch64 GLIBC 2.17 构建、ASan/UBSan host fixture、AVC-TS 联测、7 项 Python 测试通过。机上仍是 `76B84695DAE24472`，未执行控制或部署。

此前本地 `pilot_usbssd.so` 950040bc…（未部署）：非 Host 时分别读父设备与 DWC3 的 runtime_status，Transport 以 `UDC idle / PM susp` 等显示观察结果。只读、不唤醒；默认和 LAB 回放、ASan/UBSan、AVC-TS 写入 fixture、AArch64 GLIBC 2.17 通过。未强制切换、上电、挂载、写相机或重启。

**2026-12-29 用户确认空口后的 SDB 基线：** 新启动 im.elf PID 520，uptime 26.51 / 28.61 / 44.74 秒均见 `USB_HOST=0 USB=1`、UDC `configured / full-speed`。前两次 PORT0=0、PORT1=1（latch 与 readout 一致），drd=0、orientation=1、ss_operation=1，未见 USB 总线设备及 sdX。内核启动日志也有 `gadget started` 和 `connect done`，不能据此判定接有外部设备。AP 录像两轮均 0/0/1/1。候选包 `464490C986B2012B` 的 `USB link active` 解释已撤回，源码改为 `No host role`，保留原始 UDC 指示与拒写保护。没有切角色、上电或写盘。

**2026-12-29 后续只读复测：** 机上仍是 `76B84695DAE24472`。本次开机多次读取 `USB_HOST=0 USB=1`、`f10c0000.usb` 的 UDC `configured / full-speed`，PORT1 两段均为 1，未发现 USB 盘。未确认物理接线，不能据此认定存在电脑或 E61。im.elf 有 libUsbControl、libUsbBusPower、libInfraUsbCmn 和 libmpr 映射，未见 libInfraUsbHostStorage；仅为单进程、单时点观察。下一步先在机主确认空口时读，再单独接 E61 读。不得强制供电、切角色或重启活动连接。

**候选 `464490C986B2012B`（未部署）：** UDC 与 extcon 独立检查，已配置时显示 `Blocked: USB link active`；默认七项不变，未启用 LAB。通过模拟 USB 目标的 AVC-TS 写入测试，不表示 E61 可用。详见[模块](../modules/usbssd/README.md)。

**2026-12-29 `76B84695DAE24472`（已部署）：** 默认版 `pilot_usbssd.so` 注册 7 项，`pilot_usb_storage.so` 2 项，未启用 Host LAB。上一包 `BF8336D74A369EE2` 下 SDB 读到 `soc:fusb_otg` 为 `USB_HOST=0 USB=1`，未见 USB 盘，不能假定 E61 仍连接。控制器 `20180626` 在 `internal latch:` 和 `readouts:` 各报一次 PORT1=1，旧解析错误地把两条当成重复值。现已用真实输出回放，允许两段相符，缺失、冲突或同段重复都拒绝。未实测 E61 供电、枚举或外录。新增显式目标和 `.part` 写接口只在主机模拟拓扑验证，机内菜单没有接入编码源或自动写盘。

**2026-12-29 诊断项：** 正常版 7 行，LAB 9 行。末尾增加供电状态、总线枚举、外录预检。`PORT1=?` 表示无法确认，0/1 是系统报告，不是实测电压。Root/Dev/MSC 分别统计根集线器、外设、存储接口。挂载后 Q/N 是队列参数，不是写速。只读双采样不一致时重新扫描。没有已验证的录制目标，Record 保持 Blocked；本轮没有切角色、挂载、写盘或替换媒体。后续先对照空口和接盘两次读数，再决定排查供电、枚举还是挂载。

参考实现：`reference/sony-a7m4-custom-firmware` Method 19（A7M4 已实机验收）。
目标：FX30 6.01，pilot 模块线（不动 ramfx/）。

**2026-12-29 历史卡包 `38BB8E765C3A7F7A`：只读诊断，未实现外录。** 真机日志确认 USB SSD 注册 4 项，用户读到从设备、No USB disk、未见、未见。用户确认 SanDisk E61 双 Type-C 直连，指示灯不亮；实际供电未知。四行来自同一次采样，不能据此判断盘或线损坏。按任一项重新采样，不自动切 Host。见[当前模块说明](../modules/usbssd/README.md)。

下方手工 Host 和双 root hub 是此前独立实验，不代表本卡包主动切换了角色，亦非 SSD 枚举或录像证据。

## 兼容性矩阵（真机已核实）

| 层 | A7M4 | FX30 6.01 | 结论 |
|---|---|---|---|
| 内核 | 4.9.337-scel | **4.9.337-scel+**（同版本） | ✅ 同代内核 |
| USB 控制器 | DWC3 `f10c0000.usb` | 同 | ✅ 一致 |
| Type-C/OTG | beets + `/proc/udm/*` 直写 | `usb_beets.ko`/`usb_portMonitor.ko`/`usb_buspwr.ko`/`usb_current.ko` **均已加载**，`/proc/udm/{fusb,usb_portMonitor,...}` 存在且可写 | 节点相似，不证明 ABI、供电策略或回退相同 |
| Host 仲裁 | A7M4 独立实现 | 原厂 `StartHost(0)` 曾返回 -5；有实际注册调用点 | 不能推断已初始化或可以绕过仲裁 |
| 内核 host 栈 | daemon 需自载模块 | `xhci_hcd`/`xhci_plat_hcd`/`usb_storage`/`sd_mod`/`scsi_mod`/`usb_current` **开机已加载**（`/proc/modules` 实测） | ✅ 无需 insmod |
| UAS | 自建 `uas.ko`（去 RTL9210B 黑名单） | kmod 列表**无 uas.ko**；usb-storage BOT 已加载可用 | Stage 2+ 事项 |
| 媒体层 | libInfraMediaCommon/Detect .so 补丁 + 虚拟卡槽接管 | 两库均存在且导出全部 `mcmn_drv_*`/`InfraMediaDetectThread*` 符号 | Stage 2 事项，见下 |

## 历史单次角色翻转记录（真机 dmesg，不再复试）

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
`/sys/bus/usb/devices/` → usb1/usb2 root hub；`PORT1=1` 是状态报告，不证明对外供电。
该轮曾回到 Gadget，不代表任意前态都能恢复。sysfs power/control 路径与 A7M4
逐字一致：`/sys/devices/platform/soc/f1080000.usbs/{,f10c0000.usb/}power/control`。

## `StartHost rc=-5`：原因未确定

[原厂固件复核](../modules/usbssd/role-evidence.md) 已找到非工厂注册和配对注销。上下文未初始化、注册槽占用或服务失败都可能产生 -5。旧的“零调用方、仅工厂模式”推断撤回。

## 历史版本记录，不适用于当前构建（`pilot/modules/usbssd/`）

| 组件 | 状态 | 说明 |
|---|---|---|
| `pilot_usbssd.c` 骨架 | ✅ | 状态机、`usbssd.bin` 持久化、4Hz 监督线程、菜单注册 |
| `usbssd_storage.inc` | ✅ | `/dev/sd*` vendor/model/sectors/驱动/mount 只读探测 |
| `usbssd_menu.inc` | ✅ | Host Mode(BOOL)+Status+Disk+Restart 四项 |
| `usbssd_usb.inc` host 拉起 | 历史失败 | `UsbIfWrapper::StartHost` 曾返回 -5。已撤回照搬 A7M4 底层切换的计划。 |
| host fixture 测试 | ✅ | `tests/test_usbssd.c` PASS（run.sh 已含） |
| 交叉编译 | ✅ | aarch64、GLIBC≤2.17、无 TEXTREL、17.6KB |
| 真机加载 | ✅ | 15 模块包已部署，`index=15/15 status=0` |

### 已撤回的 A7M4 移植设想

历史方案混合了端口策略、runtime PM、直接角色翻转、CC 选择与磁盘轮询。FX30 上未证明这能建立原厂 Host 会话或安全回退。保留[对照来源与差异](../modules/usbssd/role-evidence.md)，不再列作实机操作步骤。

## 历史规划（非当前实施步骤）

1. **模块 host 路径重写**（已撤回）：原拟将 A7M4 的直接切换序列落到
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

## 历史样本与未完成的真机验收

- [x] `PILOT_USBSSD_LAB=1` 构建包，modules.json 含 pilot_usbssd.so
- [x] 模块加载 status=0（15/15），menu 4 项注册
- [x] 历史样本出现 Host 和 xHCI 双 bus；不证明持续供电或实际吞吐
- [ ] 插 USB-C SSD → `/dev/sda` 出现（型号/容量/驱动 usb-storage）
- [ ] 独立存储会话经原厂资源仲裁，失败能释放本会话资源
- [ ] 关闭时先完成写入和安全卸载，再释放会话并核对原厂状态
- [ ] 拔 SSD → 状态回落，无 kernel oops
- [ ] 录制测试：SSD 能否成为录制目标（stage-2 gate）
- [ ] 休眠唤醒后状态一致

## 红线

- Host 与 USB Gadget 共用端口，可能中断 PTP、USB streaming 和手机遥控。Wi-Fi SDB 不是独立恢复通道，机身无响应时同样可能失联。
- 不直接翻转角色、强制供电、切 CC 或手写 runtime PM；不盲写 Backup/PDT 或媒体结构，不拦截原厂保护事件。
- 旧版关于“任意状态可逆”的保证作废。不能确认当前归属、供电或安全释放时停止操作，不自动重试、不自动重启。
