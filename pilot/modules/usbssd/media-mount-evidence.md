# FX30 6.01：USB 磁盘到原厂卷的分层证据（2026-12-29）

承接 [role-evidence.md §2.3](role-evidence.md)。仅静态读取 `qemu/output/dbg15/lib`，没有运行样本、访问相机/SDB 或读取新 Backup。下列地址为各 ELF 的十六进制虚拟地址，结构偏移和属性索引默认十进制。`appFw.so` 的挂载入口见 §7–8；全媒体枚举、插拔过滤和 Host 广播排查见 §9。不能把反汇编器显示的最近导出符号 `Application_System_Init+…` 当成实际函数名。

**结论：原厂应用的卷挂载走 `Fsys_Mount` → PrFILE，返回盘符。`InfraMediaMountThread::Mount` 自身只打开媒体驱动，既不调用 `Fsys_Mount`，也不是 Linux `mount(2)`。两者由上层按不同属性分别选择，并不是必经的串行链。** 未证明本机有一条已启用的 USB 自动挂载策略，也未证明哪道门在某次插盘时实际失败。

## 1. `0x1001` 不是媒体 ID，也不是 `/dev/sda1`

- `libInfraUsbHostStorage.so` 45dc–461c：比较字符串前 7 字节 `/dev/sd`，以类型 `0x1001`、序号 0 查询媒体 ID，然后连同路径交 `SetStorageInfo`。4574–45c0 的 `/dev/sr` 为 `0x1000`。4eb0–4f10 要求路径指针和媒体 ID 非零，3918–391c、4ea8 读有效位；45d0、472c–4748、4664–466c 有效才走内部 `ObjMsg(1,5)` / `PostEvent`，不是卷完成通知。前缀匹配不区分 SSD、机械盘、U 盘或分区。
- 439c–43ac、4420–44c4：`0x1001` 选择属性 **2**，向 `0x80cf016d` 查 `0x1004`，要求通信和返回状态成功、数量大于索引。`libInfraMediaConfig.so` 6424 → 4568–460c：非零属性按 16 个步长 `0x110` 的表项查 `[项+72+属性]`，不是拿类型作媒体 ID。属性 2 是 **USBDEVICE**，不是 11 `SLOT_SSD`、32 `MOVIESTILL`，亦不是 3 `USBEXTERNALDVD`。
- 配置表 `m_medCfgDevInfTbl`（重定位 1bfa8 → 81e8；4810–48c8）每项 `0x1c`，+0 为 u16 设备 ID、+2 路径、+24 类型。8840/885c/8878/8894 对应 `d600/d610/d620/d630` → `/dev/sda`…`/dev/sdd`，类型 7；88b0/88cc 的 `d700/d710` → `/dev/sr0/1`，类型 8。8958 的 `da00` → `/dev/usb_ext0` 也为 7，不能只凭 7 选路径。实际路径由当前有效媒体配置给出，不是固定选 sda。

## 2. 属性和阻断点（可独立复核）

`libInfraMediaConfig.so` 5d4c–5d58、4620–4660 把 16 字节逐位展开到 `MediaConfigInfo+68`。`PrintMediaInfoByAttribute` 7678–7684、7840–787c 用 **92f0 的有符号半字跳表**，目标 `0x7858 + 4 * int16_le(table[i])`，按消息基址 +96+i 打印，不能按字符串排列猜编号：

|i|目标 / 字符串|原厂名|
|---:|---|---|
|2|7858 / 9c55|USBDEVICE|
|3|789c / 9c41|USBEXTERNALDVD|
|11|78cc / 9bf1|SLOT_SSD|
|16|78d8 / 9bdd|USE_FSYS|
|17|78e4 / 9bc9|USE_MEDIAMOUNT|
|32|7908 / 9b8d|MOVIESTILL|
|66–68|7a28/7a34/7a40|FRONT_RM1/2/3|

1. **入表**：5ed8–5f18 先 `OverWriteTypeInfo` 再 `ChkSupportFunc`，返回零跳过。466c–46a4 先看配置 +76/+77，未命中才由 +70（68+2）检查 `funcUSBHost`。所以历史 Backup 单字节为 1 不证明存在有效 USB 项，更不证明属性 16/17。`MediaMount` 6e90–6f78 用 `0x1004` 返回列表逐 ID 建线程，6cc8–6cf4 按 ID 找线程。无对应项不会仅凭新 Linux 节点创建挂载动作。
2. **应用取配置**：`appFw.so` 3936b38 为 `model::sequence_media_mount::exec_mount()`，2d08988–2d089bc → 2dd9bcc → 2e4fe18 查 `0x80cf016d/0x1000`。2e4ff80–2e4ffe4 把有效位、路径和属性分别送至输出 +0、调用方给的路径缓冲区、输出 +8+i；+136 是结果。失败或无效走 2d08c00，清 w26/w28。此处输出在 x29+7456，故 2d089c0–2d089f4 的 `0x1d38/0x1d39` 正好是属性 16/17，不是设备类型。
3. **驱动层可跳过**：w28=`USE_MEDIAMOUNT`。2d08a0c 为零跳 2d0d284 → 2d08cf4，仍可进入 Fsys；非零在 2d08a24 → 2dd9dcc → 2e50a30 发 Mount。2e4ef24 查询失败则返回包装层 `0x1b`。2d08a28–2d08a70、2d08c18–2d08c78 分流：包装层 0 或 `0x24` 继续查状态，`0x22` 到 2d08d18（Locked media，39366ef），`0x27` 到 2d08d9c（Unsupported media，3936718），其余错误经 3936746 记录；这些错误路径不直接进入本轮 Fsys。包装层码不能和原始错误混用：2e4ec10–2e4ecc4 将原始 10 转 `0x24`；已打开不是必然阻断。
4. **卷层独立门控**：2d08cf4–2d08e30 中 w26=`USE_FSYS` 为零，或 `[x19+852]` 的 32 位值为 1，均跳过本次 `Fsys_Mount`（2d09864/2d0986c 清盘符）。没有证据给 +852 命名。通过时 x25 是前述路径，2d08e30 → 2dd9ee4 → 2dd9f0c → 2e5120c。另一个直接调用点 2d064ec 也使用同一包装器，不能把本段条件推广到所有入口。

## 3. 驱动动作与回包

- `libInfraMediaMount.so` 6c38–6d1c 校验 24 字节头、声明长度、媒体 ID，取命令低 16 位。1f600 重定位指向 9c98 `Mount`，1f610 为命令 `0x1000`、版本 1、最小载荷 16；1f620/1f630 的 `0x1001` 是 **Unmount**，无关 USB 类型。a084–a12c、a158–a160 查表并校验版本及下限。
- 9ce4–9d00 已有句柄返回原始 10。9d70–9dc8 向 MediaConfig 查询当前 ID；9e40–9e88 直接检查回复 +28 有效位，复制 +32 路径，不能把发送成功当有效。9e14 `mcmn_drv_open` → 9e9c `setowner` → 9ea8 `getinfo`；9ed8–9f74 信息首字 bit 3 置位时还要 `setmediapower(1)`，失败有关闭及重置路径。9d08–9d1c 回填两个字，并非 Fsys 盘符。`libInfraMediaCommon.so` 1a148、1a21c、1a350 可见驱动与根设备查找。
- **异步完成**：`appFw.so` 2e50a90–2e50ab4 组 `0x21000`；2e4f480–2e4f524 注册动态回复队列（回调 2e4f18c），目标 `0x00b08170`，立即状态为零才继续收回复。`MediaMount` 6cfc–6dac 的 bit17 分支封装内部 `0x80001003`，a29c–a408 取参数 1002/1003/1004，a37c 用低命令 OR `0x40000` 得 **`0x41000`**。a39c–a3dc 填头 +8 media_id、+12 err_code，a408 → a238–a258 按请求携带的回复 ID 发 24 字节头及载荷（字段名见 c213–c297）。回包也可报告失败。bit16 同步路径 6dcc–6e10 则直接分派、6df0 回填 +12，不应一律等待异步事件。
- **插拔不是挂载完成**：`libInfraMediaDetect.so` 9e1c–9e40、9f78–a04c 按属性 66–68 选 RM，否则 InOut 回落 Default。Default::StartInOut e56c–e644 要有对应项且未启动；e46c–e554 查询配置，错误或无效可返回设备 ID 0，e5e8–e61c 仍将结果带入通知。d40c–d534 的 `NotifyInOutEvent` 组 **`0x81001`**（v1，16 字节载荷），目标是订阅 notifyId，载荷 +0/+1/+2/+4 分别为状态、hold、u16 配置设备 ID、removeCount（12266/122a1）。这里未见直接调用 Fsys。不能假定某个 USB 项一定走 RM 或 Default。

## 4. 卷动作与真正的成功证据

`appFw.so` 2e51220–2e51258 选择 `0x100/0x300`，以路径调用 `1593b80 <Fsys_Mount@plt>`。2e5125c–2e512c0 处理同步返回，成功日志 398c48b、398c4a3、398c4c2 分别是 `Fsys_Mount OK`、输入路径和输出盘符，失败 398c4e1。2d08e34–2d08e5c 取包装结果/盘符、记录结果，2d08ed0–2d08ee0 另分流 `0x2d/0x35`，后者进入 Unformatted media（2d09448，393676e）。**本段可证的卷完成是同步返回与有效盘符，不是 0x41000；未定位到可归属于 USB Host 的独立卷完成广播。**

`libInfraFsys.so` 30790 → 30898 → 2da2c，2da64 先按路径查设备。2bc64–2bd04 读 `g_fsysDepDeviceInfo`（b3f08 → b3628，38 项，b3630 → b3640 `m_deviceFileInfo`，步长 0x28），匹配后仅接受结尾、斜杠或反斜杠。**`/dev/sda1` 不匹配 `/dev/sda` 的表项**，与 MSC 的宽前缀检查不同。b3a50/78/a0/c8 四项指向 9cb63/6c/75/7e 的 `/dev/sda`…`d`，各项 +24 重定位到 `fsysDepMCmn_Open`（50474，504c0 调 `mcmn_drv_open`）。2db0c 查无设备返回 `0x80000041`，2da90 已有槽走 2db00 `0x80000021`。正常分支 2dab4 `PrFILE_Attach` → 2dac8 调 2d130 → 2d268 `PrFILE_Mount` → 3d964 `pf2_mount` → 54c74 `PFVOL_mount`。这四个 Infra 库没有 `mount` 导入，不能据此排除系统其他路径；Linux 挂载表不是这条路径的充分或必要验证。

## 5. 复核与局限

可对样本用 `readelf -rWC` 核对重定位、`aarch64-linux-gnu-objdump -dC` 核对分支、`-s` 核对数据，`strings -tx` 对日志。已有三份反汇编在 `pilot/local/usb-cp-20261229-205756/`。SHA-256：

```
33b4c61c39f724e08e1bc4d07fd505a799ee37a9c1f37a43fffc7c2c9c8f75ad  libInfraMediaMount.so
4c1dbb303cf9d2d762723e0eb2266309c83aefe7d50f050fc8baa3964e4ea70d  libInfraMediaDetect.so
483548d53dfbe941b6e66486d8d18ee3930bfd726fa524aa73a0ca6ac275c486  libInfraMediaConfig.so
58675a70aeed2d271badfd5f617fa3dcac8d5f2be407fb6b39a5d9c9e622781a  libInfraUsbHostStorage.so
1ddec7e4d903eaca7cdc7901936b99a9bf97bc52f67259cd3ebb3ee60620b40b  libInfraMediaCommon.so
ec0dcdfa2bd0bb9236137821ecd620ea4c726adc4b5455da9ced25287f158651  libInfraFsys.so
72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883  appFw.so
```

尚缺：本机运行时 USBDEVICE 项的 ID、有效路径、属性 16/17、+852 实值，HostStorage 内部事件或 Detect 订阅者到 `exec_mount()` 的调度证据，以及对应同一媒体的 Fsys 返回和盘符。不能据此声称已自动挂载、支持某一分区格式或可作为录像目标。未改任何门控。

## 6. 新证据：历史 Backup 中 USBDEVICE 的 16、17、32 全为 1

离线样本 `dumps/Backup-wizard-complete.bin`（2026-12-09，SHA-256 `915909d6b3971ac9889ed73683b6b079a4fd019403bff5b687ac6d893c9531bf`）。用 `tools/pdt_common.py` 的 `parse_banks` 分段、`parse_props` 逐段按键取值，两个 BK4 校验均通过（018c0069、0946fd32）。**仅 bank0 有 0x00cf 子系统**，bank1 无此表，不是双份佐证，也不是属性为零。

- `libInfraMediaConfig.so` 5e90–5ebc、5f1c–5f24 遍历 i=0..15；5bbc–5bd0 构造首键 `(0x33000+0xc00+i)<<6 = 0x00cf0000+64*i`。51dc–5224 的 `Backup_read_multi` 读连续 64 个键到逐字节递增的目的地址，不满 64 则 5240–524c 整条清零。5b8c、5bd4–5c00 读记录 +0 的小端 u32 媒体 ID 和 +4 的小端 u16 设备 ID。5d4c–5d58 从记录 +11 展开属性，`attr[j]=(record[11+j//8]>>(j%8))&1`（4620–4660）。
- bank0 的 16 条记录均有完整 64 个单字节属性，**仅 i=7 命中属性 2**。键 `0x00cf01c0..0x00cf01ff` 逐键核对对应文件 `0x65ae8..0x65b27`。首 6 字节 `00 20 00 00 00 d6` → **media_id=0x2000，device_id=0xd600 → `/dev/sda`**。+11 起 16 字节为 `05 00 03 00 41 00 00 00 00 00 00 00 00 00 00 00`。

|属性|Backup 键|文件偏移|原字节及位|值|
|---|---|---|---|---:|
|2 USBDEVICE|00cf01cb|65af3|05 bit2|1|
|16 USE_FSYS|00cf01cd|65af5|03 bit0|1|
|17 USE_MEDIAMOUNT|00cf01cd|65af5|03 bit1|1|
|32 MOVIESTILL|00cf01cf|65af7|41 bit0|1|

完整置位集合为 `{0,2,16,17,32,38}`。属性 1 `INIT`、11 `SLOT_SSD`、66–68 `FRONT_RM*` 和 69 `REMOVABLE` 均为 0；对照 i=0、1 两张卡的 `INIT`、`REMOVABLE` 均为 1。按 §3 的线程选择逻辑，若该记录原样入表，则 InOut 走 Default 而非 RM。不能仅据 `INIT=0` 断言阻止热插拔，尚缺调用方证据。

同段 `0x010d0085=1`，属性 8/9 未置位，按 466c–46a4 可走 USBHost 支持判断。4780–480c 的 `OverWriteTypeInfo` 仅条件改写连接项 ID，并不改这组属性。因此**本历史样本不支持“缺少 16/17/32 导致未挂载”的解释**。仍需区分运行时有效性、事件调度、+852 门控及 Fsys 返回；`MOVIESTILL=1` 不是可选录像目标或已写入的证明。

## 7. appFw 逆追：槽号不是媒体 ID，+852 来自模型快照

2026-12-29，工作树基线 `9760f5a`（已有未提交改动），仅离线复核 §5 同 SHA 的 `appFw.so`，用 `pilot/local/media-mount-follow/b.py` 查 `.text` 直接 B/BL，另读 AArch64 指令和 ELF 重定位。**排除的是已定位入口直接把插入事件 ID 传给 `exec_mount` 的解释；没有排除上游先更新模型再派发。**

- `b.py 2d086fc` 仅命中 `2d0d4a8`。`run`（2d0d47c，字符串 3936b68）保留 this 后立即调 `exec_mount`。虚表项 46ed488、46ed4c0、46edfa8 都指向该 run，分别对应 slot1、slot2 和基类（RTTI 名 3933030、3933058、39366d0）。派生构造 2c2216c、2c22698–2c226a0 分别传索引 0、1；**还有通用入口** 271806c–2718080 携 `0x21` 和对象 +16 参数块，经 2c21ee8 → 2c21f20 构造，2c21f48 转 2c0d2f4。不能只数两个派生类就排除第三项。
- 共用构造 2c219f4–2c219f8 保存参数首字到 +452；2c21a30–2c21a40 经 2bd06c8 → 292fd60 从 VA `822aab4` 复制 `0x150` 字节到 +468。2d08728–2d08754 实取 `u32(this+468+112*索引)` → 栈 +220 → 2d08988–2d089a4 查询配置。三条记录不等于第三条就是 `0x2000`。2d0d4ac–2d0d4d8 选 `0x1010/0x1000` **在返回后**，不能反推本次入参。
- 2c21a70–2c21a78 把 `*29312a0()`（VA `8220540+f400=822f940` 的 u32）存入 +852，邻项 +848 来自 2931278。不是直接取本次配置的 INIT。除 §2 外，2d091e4–2d091ec 等于 1 转 2d0c464；2d0b8c4–2d0b920 等于 1 时反而对前两项走 2dd9ea4 → 2e51148 `GetRealName`（398cd28，命令 `0x11008`）。该分支不能证明卷成功，也不能据此命名为 USB 禁用位。
- `b.py 2dd9ba4 2e4fe18`：另三处 2d0639c 读取输出 +60（属性 52），2da3568、2da363c 有效后复制全部 128 个属性；复制不是判定 INIT。未定位属性 1 的下游判定。`sequence_media_start_inout::run` 的 2d0d828、2d0d9e8 分别取 +440、+444 经 2dd9be4 → 2e5006c，亦非已证的 USB → mount 边。仍缺 `822aab4` 表写入者、通用索引来源、插入事件到派发的关联和 +852 实值；直接分支扫描不覆盖间接调用。未运行固件或连机。

## 8. 冷启动写入者已定位：第三项是 SIMULATE，不是 USBDEVICE

2026-12-29，仅离线复核 §5 两个 ELF（appFw、MediaConfig）和 §6 旧 Backup，SHA 均一致。**按该样本的配置，冷启动不会把 `0x2000` 填进这三项；即使通用挂载入口传索引 2，未被改写的表也会选 `0x4000`。** 这排除了“第三槽天然留给 USB”，不排除其他调度或之后换表。

`appFw` 2b74b14 为 `model::sequence_cold_boot::run()`（39215b8、3921542）。三次调 2dd9b64 → 2dd9b8c → 2e4fc90 `GetMediaIDByAttribute`（398ce18），以属性而非媒体 ID 查 `80cf016d/1004`（2e4fcb8–2e4fd18）。下表地址为 VA；最后两列从历史 bank0 的 16 条记录逐位筛选，各属性只有一个命中，非实机读回。

|索引 / 首字 VA|属性 / §2 跳表目标 / 名称地址|设参 → 调用 → 写首字|历史记录 / ID / 设备|配置表路径（表项 VA）|
|---|---|---|---|---|
|0 / 822aab4|8 SLOT_1 / 78a8 / 9c2d|2b74b64 → 2b74b74 → 2b74ba0|i=0 / 1000 / df20|`/nondev/rm3`（89ac）|
|1 / 822ab24|9 SLOT_2 / 78b4 / 9c19|2b74bb0 → 2b74bc0 → 2b74d4c|i=1 / 1010 / df10|`/nondev/rm2`（8990）|
|2 / 822ab94|39 SIMULATE / 795c / 9b01|2b74d5c → 2b74d6c → 2b74e30|i=9 / 4000 / e100|`/nondev/simulate`（89e4）|

- **入表与首选**：MediaConfig 5634–5674、5768–5788 读 `00cf040a/0408/0404` 到 +33/+34/+41，历史偏移 65d32/65d30/65d2c 均为 1；466c–4694、4700–470c 对这三条分别检查对应开关。属性字节 65934=`01`、65974=`02`、65b77=`c0`（bit7）；USB i=7 对应 65af4=`00`、65af7=`41`，三者均不命中。`INIT` 不在这三个选择条件内。
- **空结果区别于错误**：45c8–460c 按配置表顺序收集，appFw 2e4fcb4–2e4fcd8 清输出，2e4fde8–2e4fe14 按数量复制。冷启动只看栈 +0xdc 的状态，成功取 +0x9c 的首 ID（2b74b84/2b74d30/2b74e14），未检查 +0x98 数量；成功但空列表时首字为 0，不回退 USB。非零状态走错误分支，不执行对应写入。三次写后均以 `0x13d` 调 275a768。
- **后续使用**：2b74e40–2b74ea8、2b74f4c–2b74f68 按 16f0788 返回值等于 1 组 `[0,2]`，否则 `[0,1,2]`（这里指索引对应的 ID），不改变原表。`sequence_media_start_inout` 构造 2c2144c–2c2146c 保存三项到 +440/+444/+448，但 run 成功路径 2d0d828、2d0d92c、2d0d9e8、2d0daa4 只对前两项依次调 2dd9be4、2dd9d24，2d0dabc 成功即返回。挂载 2d09118–2d0917c、卸载 2d0e948–2d0e970 所见写回从项 +4 开始，不替换 ID。

限制：另见 297508c–29750bc 经 29675ec 取值写第 0 项首字，来源及执行时序未定；未穷尽间接写入。只读对照可核对 `appFw` 加载偏移 + 上表三个 VA 的小端 u32，区分冷启动预期与插入前后实际变化。未访问设备。

## 9. USBDEVICE 能否经另一条路径进入 appFw？

**发现独立于三槽模型的全媒体枚举，但未找到独立的 USB 卷挂载入口。** 若 §6 的 USB 项原样入表并成功返回，`appFw` 可枚举到 `0x2000`，却会把它归入 `media_index=3`，在输入回调中直接返回。这是一个可定位的过滤条件，不等于某次插盘已到达这里。未找到 `appFw` 按属性 2 单查或消费 `0x6101:0xa3000` 后调度挂载的证据。

### 9.1 定向查询与全量枚举

`GetMediaIDByAttribute` 实现 2e4fc90 的直接调用只有 2dd9b8c；其包装器 2dd9b64 有以下 **6 个调用点**。另查两入口的 `ADR`、同基寄存器近距 `ADRP+ADD`（后 47 条）和全文件小端 64 位地址，未见取址引用。

|调用点|属性（十进制）|依据|
|---|---|---|
|2b74b74、2b74bc0、2b74d6c|8、9、39|§8 冷启动|
|2d413c4|9 → 8|`sequence_power_off`（393e340）；2d411ec、2d41388–2d413c4 从栈 +0xb8/+0xbc 取值，2d41598–2d415a0 步长 4、到 8 结束|
|2da3c1c、2da4dd4|35 `PC_APP`|2da3bfc、2da4da4 传 `0x23`；MediaConfig 跳表 792c → 9b51。分别是 Mass Storage 和 MTP 序列（395bdb0、395bfc8），并非 USB Host 磁盘查询|

**另一处直接组包**：2de3f44 → 2dd9ac4 → 2dd9ad8 → 2e4f850 `initialize`。2e4f8ac–2e4f914 向 `0x80cf016d` 发 `0x1004`，帧 +0x88 是消息头，+0xa0 的属性字被 2e4f8c4 清零，未重写。MediaConfig 4584–45c4 的属性 0 表示枚举已入表的全部 ID，**不是筛选属性位 0 或 INIT**。2e4f91c–2e4f97c 将数量写入 `968f298`，ID 依次写入 `968f018 + 0x28*j`，与 §8 的 `822aab4` 不是同一张表。

### 9.2 从枚举到插拔事件：在哪一步被过滤

1. 2e4f998–2e4fa34 逐 ID 查 `0x1008`，缓存项 +4 为 `idOffset`；2e4fa38–2e4fa7c 再查 `0x1000`。MediaConfig 4e20–4e48 和 appFw 2e4ffc4–2e4ffe0 对应消息 +96 起的属性数组。因此帧偏移减 `0x88+96` 即属性号。下表按**首个非零优先**排列，右列为 §6 历史样本逐项代入，不是运行时读回。

|判断地址 / 帧偏移|条件|缓存项 +8 `media_index`|历史例子|
|---|---|---:|---|
|2e4fa80 / 0xf0|8 SLOT_1|0|`0x1000`|
|2e4fb78 / 0xf1|9 SLOT_2|1|`0x1010`|
|2e4fb8c / 0x10f|39 SIMULATE|2|`0x4000`|
|2e4fb9c / 0x10b|35 PC_APP|4|`0x3001`|
|2e4fba0–2e4fbb0|以上均否|3|`0x2000` 等，并非 USB 专用|

2. 2e4fac4–2e4fb44 对每项注册 IMD 消息回调 2e4f5c8 和 InfraInput 回调 2e4f0a8，设置键表。**注册回调不等于启动检测**：`StartInOut` 的 2e5006c 经 2dd9be4 仅见 §8 两处直接调用。2e500dc–2e50100 将缓存项 +12 的队列号放入请求，发送 `0x11000` 至 `0x00af816f`。
3. IMD 回调 2e4f5e4–2e4f600 只分派 `0x81001` 插拔和 `0x82000` 温度，其他值返回。2e4f7c0–2e4f84c 用 `398cb58[idOffset]` 取键码（16 个 u32，`0x0c000003` 至 `0x0c000012`），带状态向 `0x807a0020` 发 20 字节消息。2e4fb00–2e4fb44 的键表用同一映射并填 `j+1`。此处只证发送与注册两端相符，不假设中间投递必达。
4. **明确的返回点**：2e4f0e0–2e4f110 检查 `1 ≤ event_code ≤ s_mediaCount`，取第 `event_code-1` 项；2e4f114–2e4f11c 比较项 +8 与 3，相等跳 2e4f180–2e4f188 返回。只有通过后才处理状态 1/0，构造带 `media_index` 的事件交 2a7865c。故属性 2、16、17、32 本身不能让 USB 通过此门，亦不能把索引 3 当成 §8 的第四槽。仅见索引 3 也不能反证设备类型或配置查询成功。

### 9.3 `0xa3000`、网络 Host 与卷挂载的交叉核对

- [Hotplug 取证 §5](hotplug-evidence.md) 中 `libObj` 的 `0x6101:0xa3000` 字段 `0x1002=1` 是启动，`=5` 才是识别成功。已知等待者是 **`libInfraAdjMedia` 调整工具**，不能移作 `appFw` 证据。`appFw` 全文件 135 处字节串 `00 30 0a 00` 均为文件偏移模 4 余 3，未见对齐整字。`.text` 未见以 `0xa3, lsl #12` 直接比较或加减；唯一 `MOVK W/X, #0xa, lsl #16` 在 2e4d328，前一条低半为 `0x2003`，实际比较 **`0xa2003`**（`callback_point_usbctrl`，398c420）。
- 按 `.rela.plt` 核对 `ObjMsg::GetMessageId@plt`（1592c70）的 13 处直接调用，未见 `0xa3000` 分派。容易混淆的 2e4d540 读取字段 `0x1002` 受 2e4d428–2e4d430 的消息 **`0x1102`** 限制，398bbaf 为 `req unmount num`。2e88e0c 的网络分派只接受 1–25、28–37（2e88e30–2e88e44、2e88ea8–2e88ec0）。
- `sequence_start_usb_host::run`（395e730）2db259c–2db2684 按对象 +444 的 0/1 分别走 Ether、Tethering。两支注册点 2e82b60–2e82b78、2e82e24–2e82e3c 分别指向 2e81318、2e80f44（3998728、3998778）。共用日志 `Start_USB_HOST Comp Recved.`（3997728）对应 **`0x5101/5102`、`0x4000/4001`**，不是存储识别完成。网络库内部即使另行处理热插拔，也不证明向这里转交了存储卷。
- 反查 `Fsys_Mount@plt` 仅 2e51258，仍回到 §2 的两个调用点。`appFw` **确有 Linux `mount@plt`**，但唯一直接调用 2f6e118 的包装器 2f6e0f8 仅见 2b45030 调用，固定 `/dev/nflasha30` → `/usr/data/lut`，`vfat`（390bbca、390bcc4、3b99107），不是 USB。未排除其他组件先挂卷、间接调用、动态拼包或运行时配置变化。

复核范围：`9760f5a` 工作树，§5 的 appFw、MediaConfig 和 §6 的旧 Backup 哈希一致。按 `.text` `[0x1594ab0,0x2f8bba8)` 全量扫描直接 `B/BL`，不截取前 20 条；按 §6 对 bank0 原始 16 项复算上表。仅离线静态分析，未连机、联网、运行固件或调用私有接口。
