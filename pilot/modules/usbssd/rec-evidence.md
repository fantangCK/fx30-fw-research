# FX30 6.01 外录取证：录像状态与码流所有权

## 2026-12-29 结论

CP 能观察到原厂录像起停逻辑，但未证明 CP 管理 USB-C 供电，也没有从 CP 取得视频包。**已取得卡槽 2 一轮待机 → 机内录像 → 停录后待机的三阶段样本。** 两条链需分开验证：

- 目标：见 [原厂 USB Host 与端口策略](role-evidence.md)。本轮无 USB 磁盘；不能用 CP 的录像标志代替稳定 Host、盘身份、非零容量、文件系统和读写挂载验证。
- 来源：原厂 `libmpr` 维护每路流、每个消费者的状态。返回的 ES 数据分片既没有独立所有权，也不是可直接写成 MP4 的完整文件流。不得复用原厂用户 ID、调用读表函数或推进其读取位置。现有 [写入接口](usbssd_writer.h) 接收含头尾的最终字节流；`USB SSD Record` 保持 `Blocked`。

## 真机：只读对照

基线提交 `9760f5a`，Pilot 有未提交修改；卡包 `1EC3B46242E2759A`，ILME-FX30，`im.elf` PID 519。SDB 发现包确认型号；下述 AP/CP 指令与 6.01 样本相符，不是全固件哈希。启动日志 16/16 成功、USBSSD 第 14、`FX30_LIST_7 rows=7`。卡上 `pilot_usbssd.so` SHA-256 `dd8e75a897b21c88a8fd9e47f135d6b104a1d5d011095c412b67d08f7906b44f`，与上次事故包的 USB 模块相同，整包不同。

- uptime 155.66 s：存在 Hotplug、UsbControl、UsbBusPower、BusPower 线程，未见 UsbHostStorage 线程或对应库。209.50 s：已映射 `libmpr.so`、`libInfraFsys.so`，过滤日志仅见 usb-storage 驱动注册，不等于有盘。258.30 s：未见 `/proc/last_kmsg`、`/sys/fs/pstore`，没有据此查明上次卡死原因。
- 474.57–478.03 s：前后 AP 各双读 `[0,0,1,1]`（STBY）。两次 CP 采样间隔约 1 秒，三个标志、两个候选计数均 0。USB 前后都是 `USB_HOST=0 USB=1`，UDC `not attached`、PORT1 两项为 0、父子 PM suspended，无总线设备或 sdX。不能推断插拔、电压或录像中状态。未触发 REC、切角色、写设备或重启。
- 858.26–861.82 s：用户手动录像，前后 AP 各双读均为 `[1,1,1,0]`（卡槽 2 REC）。CP `+0x6d/+0x6e/+0x6f` 两次均为 `1/0/0`，`+0x90` 为 451 → 477；以两次请求中点估计间隔 1.045 s，约 24.9 次/秒，与用户确认的 25p 相符。`+0x98` 两次均为 `0x00000000ffffffff`，不可解作实际总帧数。录像中 `+0x6e` 为 0，不能要求它持续为 1。端点均为从设备、无 USB 盘；未获取码流或操作相机。
- 950.62–954.33 s：用户确认手动停录后，AP 四组均为 `[0,0,1,1]`（STBY），CP 两次均为 `+0x6d/+0x6e/+0x6f = 0/0/0`，`+0x90 = +0x98 = 2388`。PID 519，仍无 Host 或 USB 盘。用户确认拍摄规格为 25p，机内回放约 1 分 35–36 秒。按每计数一帧估算，2388 ÷ 25 = 95.52 秒，与回放显示的秒级时长一致；未读取文件逐帧核对。
- 判读限制：`+0x6d` 在本轮随 AP 呈 0 → 1 → 0；停录后计数仍保留，不能用非零判断正在录制。初始待机两计数也相等，不能用相等判断文件已封装或写卡完成。未捕获切换瞬间，不能依赖 `+0x6e/+0x6f` 持续置位，亦未验证下一段计数何时重置。
- 私有原始记录 `pilot/local/usb-cp-20261229-205756/`：`usb.json`、`boot.txt`、`state.txt`、`pre.txt`、`standby.json`、`rec-210938.json`、`post-211111.json`。时间来源为相机 uptime 和主机 monotonic，不混用两个时钟。

## CP：从起停分支定位固定观察区

`cpapp-b.bin` SHA-256 `2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247`；以下为 Thumb 运行地址，样本偏移加 `0x108000`。先用 Monitor 的 `0x7b3544/0x7b101a` 和 `0x1a28e4/0x1b1ed8` 录像日志串与线上比对。再核对以下代码，不在机上调用函数：

1. `0x1c0388` 直接构造 `0x0115b0d0`，检查 `+0x5d` 与 `+0x88/+0xa4` 后在 `0x1c03a6` 传给 `0x1a269c`。后者 `0x1a279a` 引用 `JudgeRecStart` 日志；`0x1a2812`、`0x1a28ae` 两条路径都把 `+0x6d/+0x6e` 置 1。
2. `0x1b021e` 调 `0x63882a`，`0x638836` 返回同一对象地址。`0x1b049e` 检查 `+0x6d`，再比较 `+0x90/+0x98` 两组 64 位值。`0x1b04d2–0x1b04f8` 按此顺序给出 `PinMgr RecStop Seq ... SetMode` 日志参数 `rec_frame_cnt / total_rec_frame_numt`，`0x1b04fe` 调 `0x1a2964`。另一调用点 `0x1c049e`。`0x1a29c0–0x1a29e2` 相等路径清 `+0x6d`、置 `+0x6f`。这是代码语义，录像中已见计数增长，仍未验证与写盘帧数、首尾时刻的关系。
3. [只读工具](../../tools/cp_rec_probe.py) 每轮先读 USB 和 [AP 四项](../precapture/movie-input.md)，校验六处固定 CP 代码后，只双读 `0x0115b13c` 起 52 字节，不追指针、不采集图像。最后再读 AP 与 USB。AP 四组不全等即 UNKNOWN，CP 不投票。端点一致不保证中途无切换，跨核读数也非原子；PID 变化、uptime 回退、读失败或指纹不符则停止，无重试。

## 机身 CP 索引对照：停录不是文件同步

[本机 CP 索引](../../docs/cp-symbols-fx30.md)的 17,220,776 字节 `project-uipc` 镜像及清单内所有输出哈希已核对。与上文 stock 镜像不同，但六处探针指令均一致。[可选离线验证](../../tools/tests/test_cp_rec_probe.py)：按[本机 CP 索引](../../docs/cp-symbols-fx30.md)设置 `FX30_CP_DIR`（镜像目录）和 `FX30_CP_ANALYSIS`（索引目录）；旧的合并目录仍支持 `PILOT_TEST_CP_DEVICE`，在 `pilot/tools` 执行 `python -B -m unittest tests.test_cp_rec_probe`。未扩展真机探针范围。

- `tables_named`：`REQUEST_REC_STOP → 0x63faaa` 与 `TRIGGER_REC_STOP → 0x63fd26` 是不同入口。普通停录候选 `0x1c3c58` 在 `0x1c3d9c/0x1c3da2` 调 `0x62d46e/0x6379b0`；`0x1c3c90–0x1c3c9c` 比较 `+0x6a8/+0x6b0` 两个 64 位计数，不等时跳过终结路径。`0x1c3e2c → 0x62d38c`，`0x62d3a4` 写 `+0x6a2`，`0x62d3a8 → 0x62f4f2`。不套用到 S&Q、多编码等其他模式。
- `0x63991a` 返回 `0x01af9158`；`0x638658–0x63866c` 将 `+0x6a8/+0x6b0` 复制到 PinMgr `+0x90/+0x98`。**两组计数来自同一数据链，不是两次独立写盘确认**。未动态验证 SyncData，不能证明文件关闭、同步或所有媒体排空。
- `DFS_FACTOR_USB_CONNECT`、`DFS_FACTOR_ETHER_CONNECT`、`DFS_FACTOR_UVC` 分别位于 `0xef7419/0xef7589/0xef75a2`。未找到能由这些条目追到 Beets、PD 参数、Host 或端口独占的直接链路。不能由存在连接因子推出 CP 控制供电，也不能以未检出符号证明功能不存在。

## AP：编码分片、回绕与消费者状态

静态样本 `libmpr.so` SHA-256 `2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce`，以下为 ELF 相对虚拟地址。真机只确认库映射，不读取该库堆或缓冲区。当前 `pilot_memory_read_impl` 限制到 appFw 的可读 PT_LOAD，`APMEM BASE` 能列出其他库不代表可以读其数据。

- `ExecReady` 的 `0xdb19c` 调 `Codec::SetBufferInfo`，后者 `0x285640–0x285694` 重置多组向量末端，再经 `0x2856ec–0x285764` 从两组用户 ID 列表建表。`0x28399c` 每项 36 字节，`0x280e64` 按首字段验证 ID。`SetUserInfoByEncStart`（`0x27fccc`）按两路、位掩码及表长检查并改变状态。**多消费者结构不代表存在可占用的空闲槽**，尤其 `SetBufferInfo` 不是追加订阅。
- `0x11e010–0x11e01c` 与 `0x11e59c–0x11e5b0` 分别向视频/音频取表函数传入 writer 的 `+1092`（流）和 `+1076`（用户，十进制）。视频函数 `0x283ba0` 锁内按 0/1 分表并检查用户。`0x283f24/0x283f34/0x283f44/0x283f68` 分支会写用户状态、读位置、音频起始时间戳和元数据起点；另有 `0x283d50/0x283d64/0x283d84` 终点更新。音频函数也有 `0x284460/0x2844d4/0x2844e4` 等写路径。**`Get*InfoReadList` 并非纯读取。**
- `0x11ebb4/0x11ec1c` 分别调用 `MakeVideoEsList`、`MakeAudioEsList`。视频项步长 `0x60`，首字节为 4 时跳过构建；否则用 `u64(+8) + writer[2192]`、`u32(+16)`，类型 2。音频项步长 `0x48`，用 `u64(+16) + writer[2216]`、`u32(+24)`，类型 3。这里 `writer[n]` 表示字节偏移 n 处的 64 位值，不是数组下标。
- `GetEncESBufferAreaInfo`（`0x284af4`）按类型、流是否为零选取 24 字节描述符。视频零/非零为 `0x3b50e8/0x3b5078`，音频为 `0x3b50d0/0x3b5060`，第三字段与 `GetEsAddrOffset`（`0x281238`）一致。`GetEsAreaInfo`（`0x284a5c`）比较末字节地址，正常范围内未越环尾返回一段，越界时先尾段再从环首取余段；不应假定单包连续。尚未证明流号与主/代理的绑定。
- `0x11aa74/0x11ab98` 调 `BaseList::Add`，`0xf9370/0xf9378` 只保存指针和长度，不复制载荷。后续有 `0x11f0cc` 建传输链、`0x11f3ec/0x11f4ac/0x11f530` 更新视频/音频/元数据读取计数、`0x11f5c8` 调 `RingBuffer::UseMemory`。尚未确认 DMA 完成、数据失效边界或文件封装收尾。优先追原厂输出完成事件和有独立所有权的成品数据，不把借用指针送异步写入器。

## 0.4.0 的使用范围

旧录像会话（0.5.0 已删除） 仅在受信任提供方工作线程的 prepare、run 和明确 EOS 三个边界读取。每次以 AP 两轮完整读取夹住 CP 六段指纹与两次 52 字节快照；两端 AP 状态与槽位必须一致。与 SDB 探针不同，机内两次 CP 读取之间不刻意等待 1 秒。STBY 要求三个标志为 0、两计数相等且稳定、小于 0xffffffff；REC 要求 `1/0/0`、总数为 0xffffffff、当前值小于总数且不回退。仅是对上述一轮录像的保守策略，非其他模式的状态定义。拒绝未知、混合和读取失败，不据此创建源或自动触发录制。

`PILOT_TEST_CPAPP` 指向原版 `cpapp-b.bin` 时，host fixture 从原件地址窗口取六处指令，录像状态仍为模拟回放。真实 libx264 测试流经单次授权、模拟目标和 MPEG-TS 封装，解码第 10–29 帧逐字节匹配；不代表 Sony 取流或原生格式通过。

## 最小验证流程

主机已有授权的 SDB 环境下，每阶段单次 `python pilot/tools/cp_rec_probe.py`。不要把凭据写入命令或报告。先运行 `python -m unittest pilot.tools.tests.test_cp_rec_probe` 和 `python -m unittest pilot.tools.tests.test_usb_role_probe` 验证离线 fixture。

1. 不接 SSD，不开 USB-LAN。使用有可用空间的机内卡、普通视频模式，记录卡槽、格式、帧率、代理开关。待机基线已取得；若重启或切模式先重取。
2. 用户手动开始机内录像，确认红色 REC 后取一次样；不要为了等 SDB 长时间录制。手动停止，等写卡结束，再取一次。最后确认机内回放及文件时长。若异常立即停止取样，不尝试切角色或远程恢复。
3. 对照 AP 槽位、CP 标志与计数。仅待机一致不能证明 REC，REC 一致也不能证明取得码流、文件封装完整或 USB 目标可写。独立 Host 会话和文件系统验证仍为另外的阻断项。

## 原厂文件完成与实时取流是两条路径

[libmpr 写入结果与 SIDB 取证](mpr-evidence.md) 已区分 Writer StopCmp、MP4 收尾、关闭后可能继续 Combine、单槽写入结果 `0x1009`、全部完成 `0x100a` 与记录更新。`0x1a0` 仅转发变化，不带写入结果；单个 result 为零也不保证 SIDB 已提交或成片可读。即使后续可按身份确认已关闭的文件，复制也只能称为停录后备份。实时预录及外录仍需独立、不改变原厂读指针的编码源；不调用现有用户的 ES 读取函数，不替换回调。
