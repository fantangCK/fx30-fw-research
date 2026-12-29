# FX30 6.01：原厂 Fsys 盘符、USB 身份及容量取证

2026-12-29，只读离线 ELF。结论适用于下列原件；地址为各自 ELF VA（非文件偏移、非固定运行时地址）。未执行固件、未调用私有 ABI、未连机。下文的结构是对已存在快照的解释，不是调用或写入许可。

**结论：优先核对 `/dev/sda` 至 `/dev/sdd`，不要假定 `/dev/usb_ext0` 或某个固定盘符。** 四个 sd 节点同时命中 Fsys、MediaConfig 的 USB 类和 MediaCommon 的两套设备/根设备表。其中一套绑定 SCSI，另一套绑定 dummy。`usb_ext0` 在前两层存在，在后两套查找表中均不存在。静态候选不证明当前固件分支、物理连接、介质已挂载、可写或录像可用。Linux 缺 exFAT 驱动不能否定 PrFILE 的独立 exFAT 路径，反之也不能推出 Linux 可挂载。

## 1. 设备身份：分开三个编号空间

`libInfraFsys.so` 的 `g_fsysDepDeviceInfo` 在 `0xb3628`，首个 u16 为 38；`+8` 经 ABS64 指向 `m_deviceFileInfo`（`0xb3640`，1520 字节）。`0x2bc64..0x2bd08` 步长 `0x28`，`+0` 路径指针，匹配后只接受 NUL、`/` 或反斜杠边界。`fsys_GetDeviceId` 的 `0x2dca4` 取行 `+8` 的 u8，`fsys_GetDeviceMutexId` 的 `0x2df70` 取 `+9` 的 u8。互斥组不是设备号。不能对 `/dev/sda1` 按前缀认作 `/dev/sda`。

`libInfraMediaConfig.so` 的 `SetDevicePathByDeviceID`（`0x4810..0x4890`，GOT `0x1bfa8`）遍历 `m_medCfgDevInfTbl`，VA `0x81e8`，79 行、步长 `0x1c`：`+0` u16 配置 ID、`+2` 路径 20 字节、`+0x18` u32 类型。`ConvDeiceType2Str`（原符号拼法，`0x7518`，跳表 `0x92e0`）将 3/5/7/8 分别分派到 `0x7564/0x7594/0x75ac/0x75b8`，即 SD/eMMC/USB/USB DVD。**此类型不是下文 DriveInfo.type。**

| 节点 | Fsys 行 VA | Fsys ID / 互斥组 | MediaConfig 行 VA / ID | 配置类 |
|---|---|---|---|---|
| `/dev/sda` | `0xb3a50` | `1a / 08` | `0x8840 / d600` | USB |
| `/dev/sdb` | `0xb3a78` | `1b / 08` | `0x885c / d610` | USB |
| `/dev/sdc` | `0xb3aa0` | `1c / 08` | `0x8878 / d620` | USB |
| `/dev/sdd` | `0xb3ac8` | `1d / 08` | `0x8894 / d630` | USB |
| `/dev/usb_ext0` | `0xb3b90` | `22 / 0c` | `0x8958 / da00` | USB，仅上层候选 |
| `/dev/mmca`、`/dev/mmcb` | `0xb37f8`、`0xb3820` | `0b / 04`、`0c / 05` | `0x8258 / d100`、`0x82ac / d200` | SD |
| `/dev/mmcc` | `0xb3848` | `0d / 06` | `0x8338 / d300` | eMMC |
| `/dev/nvme0n1` 至 `nvme2n1` | `0xb3bb8`、`0xb3be0`、`0xb3c08` | `23..25 / 0d..0f` | 这张表未见同名行 | 非上述 USB 候选 |

另有 MMC 分区行 `0x0e..0x19`，分别共用 `04/05/06` 组。不要由盘符顺序推断卡槽号，也不要将 NVMe 直接归为外接 SSD。

### 底层交叉证据及反例

- `FsysDep_SetDriver` 在 `0x45f84` 经 `0x45470` 查设备行，`0x45fc8..0x45fdc` 将行指针、行 `+0x10` 指针及其 `+0x18` 分别存到驱动对象 `+0x6670/+0x6678/+0x63b8`。`0x4601c..0x46028` 调用行 `+0x18` 的回调；上述 USB 行均重定位至 `fsysDepMCmn_Open`（`0x50474`）。首次打开路径 `0x504a8..0x504c0` 传递行首设备名给 `mcmn_drv_open`。
- `libInfraMediaCommon.so`：`mcmn_drv_open`（`0x1a148`）在 `0x1a21c` 查 `mcmn_drv_mod_getdevinfo`（`0x2f15c`，按行首字符串 `strcmp`，未命中走 `0x1a228` 错误分支）；`0x1a31c..0x1a350` 取行 `+8` 别名或原名，再查 `mcmn_drv_mod_getrootdevinfo`（`0x2f0b4`，根表路径在行 `+8`）。两表步长均 `0x20`。
- `mcmn_drv_mod_init`（`0x2ee18`）按 `mcmn_param_getul(0x69)` 分支。非零：设备表 `0x6e838` ×75，根表 `0x6fba8`，sd 四行分别起于 `0x6f018` 和 `0x700c8`；根行 `+0x10/+0x18` 重定位到 `mcmn_drv_scsi_reject / mcmn_drv_scsi_mount`（首行 `0x700d8/0x700e0`）。零：设备表 `0x6f198` ×68，根表 `0x703a8`，sd 四行分别起于 `0x6f8d8` 和 `0x708a8`，对应 `dummy_reject / dummy_mount`。未确认 PID520 的参数值。SCSI 分支中 NVMe 首根行 `0x70148` 的回调为 `nvme_reject / nvme_mount`。
- 两套设备表及根表（首空路径前分别 53、50 行）均无 `/dev/usb_ext0`。MediaCommon 的该字符串 `0x52463` 的 RELATIVE 引用 `0x6aef8` 属于 `g_mcmn_log_devicename2id`，`0x803` 是日志编号，不是可打开的驱动行。不能排除固件其它重映射路径，但不能用这条字符串证明存在此后端。

## 2. 盘符与设备的双向关系

以下未注明均为 `libInfraFsys.so`。`G = g_fsys`（`0x12e720`，GOT `0xb3fa8`）；`D` 指同一个运行时驱动对象。指针均 64 位。

- `Fsys_GetMountDrives` `0x31100`：`0x3119c..0x311c4` 在锁内按前 26 个指针是否非空组成 A–Z 位图。`0x2bbe4..0x2bc28` 通过 `g_fsysCharConv`（`0x950d0`）折叠大小写，`i=大写盘符-'A'`，范围 0..25，`D=ptr(G+8*i)`。
- **反向** `Fsys_GetDriveLetter` `0x315fc` 接受设备路径而非盘符。`0x316cc` 查表，`0x316d4..0x31704` 取互斥组及设备 ID，锁内查 `ptr(G+0xd0+8*id)`，非空时返回 `u8(D+0x13)`，无项等情况返回 0。`0x29130..0x29150` 原厂命令消费者按 `%c` 打印。`0x2a7a4..0x2a7b8` 对以 `/` 起头的路径调用它。
- **写入侧静态佐证**：`0x2cf08..0x2cf60`、`0x2d06c..0x2d124` 有指定/动态选字母逻辑；`0x2cf74..0x2cfa8` 复制挂载名到 `D+0x17d8`，写 `D+0x13`；`0x2d020..0x2d02c` 将同一 D 放入 `G[i]` 与 `G[26+id]`。`0x455c4..0x455d8` 区分外部盘符 `+0x13` 和内部 PrFILE 字母 `+0x12`；`0x45700..0x4572c` 分别打印挂载名与 `ptr(D+0x6670)` 行首打开名。
- **判据**：同一稳定快照内交叉核对两张指针表、D 的外部字母、挂载名、打开行及其 ID、USB 配置类。空值、冲突、换盘或未完成挂载均只能记未知；映射存在不等于文件系统可用。`0x2d268` 另有 `PrFILE_Mount` 及错误处理。

## 3. 文件系统、容量及只读状态

- `Fsys_GetDriveInfo`（`0x31200`）按字母，`0x31354..0x313ec` 解析、尝试加锁、复验 D、可能调用驱动回调，再经 `0x2cb64` 组装。`Fsys_GetDeviceInfo`（`0x31424`）按设备名，`0x31540..0x315c4` 申请临时对象、调用 `FsysDep_SetDriver`、驱动回调并释放。**不是无副作用 getter**。`0x2c9b4` 清零 `0x88` 字节，`0x2cb3c` 将设备结果的 filesystemType 置零，不能代替已挂载卷的 DriveInfo。
- 两种输出均为 `0x88` 字节，非驱动对象本身。原厂打印消费者 `0x270cc..0x272a8`、`0x272ec..0x274cc`：`+00 u16 status`、`+02 u16 type`、`+04/+08/+0c/+10 u32 blockSize/recordingUnit/guaranteeUnit/allocationUnit`、`+18 u64 allocationUnit64`、`+20 u16 speedClass`、`+22` 起 64 字节 ID 区、`+64 u32 transferRate`、`+68 u16 filesystemType`、`+6c/+70/+74 u32 pgType/pgLoopType/numOfStream`（偏移十六进制）。`libInfraAdjMedia.so 0x11b4c→0x11b60→0x11b68` 实际串联路径→盘符→DriveInfo，并以 `+0x78` 判断 LFN 支持。
- **RO/WP**：`P=ptr(D+0x63b8)`；`0x455b4..0x4566c` 对 `u32(P)` 分别将 `0x01/02/04/40/80` 打印成 `wp/ro/bbo/nom/fake`。`0x2ca0c..0x2ca78` 复制相关位到结果 status，`0x2cba0..0x2cba8` 转入 DriveInfo。`status & 3` 非零是明确拒写证据，零不证明可写。`PFVOL_IsWriteProtected 0x7fad8` 另测卷 `+0xf638` 的 `0x10100`，不能混用掩码。`0x45788..0x45798` 将 `u64(P+0x30)` 打印为 total sector，非剩余空间。
- **卷格式**：`PFFAT_ReadFATEntry 0x6eaf4` 对卷 `+0x38` 分派，跳表 `0x9d5a8 = 03 02 00 01` 对应 FAT12/FAT16/FAT32/exFAT。`PrFILE_Mount 0x3dd74..0x3ddb4`、`0x3dfa8..0x3dfc0` 通过 `0x953fc` 跳表映射至 `D+0x17c0` 的 u16 **1/2/3/4**，其它为 0；`0x2cc3c..0x2cc40` 复制到 DriveInfo `+0x68`。`0x8714c` 比较 EXFAT 标识，`0x872b4..0x872b8` 写内部类型 3，与此相符。
- **容量**：`Fsys_GetFreeSpace 0x34198` → `0x34288` → `0x2bde4` → `PrFILE_getdev`；结果 `0x34` 字节。`0x27538..0x275e8` 依次打印 9 个 u32：`+00/04/08/0c/10/14/18/1c/20` = totalCluster/freeCluster/freeBlockCluster/freeAllocationUnitCluster/freeClusterInCurrentAU/stateFreeClusterInCurrentAU/bytePerSector/sectorPerCluster/bytesPerDirEnt。`appFw.so 0x2e51bd4` 成功后 `0x2e51c18..0x2e51c3c` 计算总/空闲字节 = 对应簇数 × 每扇区字节 × 每簇扇区数。离线解码应校验几何非零、空闲不超总量及乘法范围；不要拿 allocationUnit 当容量。
- **缓存风险**：`0x2be38..0x2be54`、`0x2cc88..0x2ccb4` 分别缓存到 `G+0x26ed8+i*0xc8`（FreeSpace）及 `G+0x26f10+i*0xc8`（DriveInfo，`+0x88` 处另有有效标志）。`0x342e4..0x34308`、`0x312c8..0x3133c` 有竞争时回退缓存且返回成功的分支。两份结果不保证同代，不能单独作为热插拔身份或安全授权。

## 4. 调用交叉核对与可复核范围

- `appFw.so` 的 PLT 调用点：`0x2e514c4` GetDriveLetter（返回一字节），`0x2e51510` GetDriveInfo（`0x2e51528..0x2e51548` 拆 status 位 0、1、2、5，`0x2e5154c` 读格式），`0x2e51740` GetDeviceInfo，`0x2e51bd4/0x2e51e6c` GetFreeSpace。`libmpr.so 0xbdd78/0xbde80` 同一 `w24` 盘符查询 DriveInfo/FreeSpace，后者 `0xbde9c..0xbdea8` 取几何字段。以上为代码调用关系，未实测执行。
- 原件 `qemu/output/dbg15/lib/`，SHA-256：

```text
ec0dcdfa2bd0bb9236137821ecd620ea4c726adc4b5455da9ced25287f158651  libInfraFsys.so
483548d53dfbe941b6e66486d8d18ee3930bfd726fa524aa73a0ca6ac275c486  libInfraMediaConfig.so
1ddec7e4d903eaca7cdc7901936b99a9bf97bc52f67259cd3ebb3ee60620b40b  libInfraMediaCommon.so
72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883  appFw.so
2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce  libmpr.so
f742f7d7691e8602a1845cc94afe9f2cac41fc3dbc40c71398a56a7a5416e7d1  libInfraAdjMedia.so
```

交叉使用已有 `pilot/local/usb-cp-20261229-205756/InfraFsys.dis`、`.sym`、原件 ELF 动态符号/重定位、AArch64 分支目标及表内容。复核时注意这三份 Infra 库的第二个 LOAD 段 VA 与文件偏移相差 `0x10000`，部分指针必须解析重定位。未确定运行时媒体参数、实际挂载、文件系统写入与录像管线接管。
