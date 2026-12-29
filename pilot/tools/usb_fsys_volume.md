# FX30 6.01 原厂 USB 卷双快照验证

只分析已有的两份本地普通 JSON 文件，不采集、不访问快照中的路径或地址、不调用固件、不写文件。仓库根目录：

```sh
python -B pilot/tools/usb_fsys_volume.py first.json second.json
python -B -m unittest -v pilot.tools.tests.test_usb_fsys_volume
```

stdout 为 JSON。退出 `0` = 两次观测通过本工具的一致性检查，`1` = 状态异常、证据不足或有变化，`2` = 文件或格式错误。查看 `samples[].issues`、`ordered`、`changed` 和 `changed_byte_offsets`（从 0 起，十进制）。**结果不是写入授权**。两份相同缓存不能排除旧数据或中间拔插，也不能证明原厂实际选中 SCSI 而非 dummy、可写或可录制。

## 单份输入

UTF-8，≤64 KiB。下列键全部必需，不接受重复或额外键；数值均为无符号 JSON 十进制整数，HEX 为连续十六进制字符串，无 `0x`。字段来源见[原件取证](../modules/usbssd/fsys-drive-evidence.md)。`tests/test_usb_fsys_volume.py` 的 `sample()` 是完整**合成**示例，不是实机数据。缺失证据不要补零或由期望值反填。

| 顶层键 | 已有观测中的来源 |
|---|---|
| `session`, `sample_ns` | 采集元数据：同一进程生命周期的标识字符串、严格递增的单调时间（纳秒） |
| `fsys_base`, `g_fsys_hex` | libInfraFsys.so 的 ELF 加载偏差；`G=fsys_base+0x12e720` 起 512 字节，小端 26+38 个指针 |
| `letter`, `drive_ptr`, `external_letter` | 结果所属大写盘符、驱动对象 D 的地址、D+0x13 实际外部字母字符串（不是 +0x12） |
| `mount_name`, `filesystem_type` | D+0x17d8 挂载名字符串、D+0x17c0 的 u16 |
| `row_ptr`, `open_name`, `device_id`, `mutex_id`, `row_data_ptr` | `R=ptr(D+0x6670)`、行首指针所指名称、R+8/+9 两个 u8、`ptr(R+0x10)` |
| `p_ptr`, `p_status`, `p_total_sector` | `P=ptr(D+0x63b8)`、`u32(P)`、`u64(P+0x30)`；后者只核对非零和稳定，不假设单位等于 Linux size |
| `drive_info_hex`, `free_space_hex` | 同盘符的原厂有效结果原始字节，分别 0x88、0x34 字节，小端；不能用 DeviceInfo、D 或来源不明的缓存代替 |
| `block` | 独立的 Linux 块设备观测对象，键见下文，不是 Fsys 字段 |

`block`：`name` 与 `dev` 必须严格配对：`sda` → `8:0`、`sdb` → `8:16`、`sdc` → `8:32`、`sdd` → `8:48`。拒绝串盘、分区号、其他主设备号或前导零。其余字段中，`inode` 为块设备 sysfs 目录 inode，`sysfs_path` 为解析后的完整 `/sys/devices/.../usb1/1-2/1-2:1.0/.../block/sda` 路径，`transport` 为对应 USB 接口驱动名 `uas` 或 `usb-storage`。`size_512` 为整盘 size（固定 512 字节单位），`logical`、`physical` 为逻辑/物理块字节数，`ro` 为整数 0 或 1。

USB hub 允许父设备目录直接嵌套，不要求每个父 hub 都有接口目录。逐层核对总线和端口前缀，末端必须有与设备匹配的接口。例如 `sda`（`8:0`）接受：

```text
/sys/devices/platform/usb2/2-1/2-1.3/2-1.3:1.0/host0/target0:0:0/0:0:0:0/block/sda
```

## 判据与边界

- 要求 `G[letter-'A'] == G[26+device_id] == D`，D 在两表各唯一，挂载名、打开行地址/ID/互斥组及块名一致，仅 `/dev/sda` 至 `/dev/sdd`。`config_id_from_table` 是静态查表结果，不是观测到的 DriveInfo.type。64 字节 ID 全零或全 FF 视证据不足，其他值也不保证唯一。
- 卷类型 1..4 分别是 FAT12、FAT16、FAT32、exFAT。仅命名 `wp/ro/bbo/nom/fake`，其余位不猜测；交叉检查 `status == (p_status & 0xef)`。任一状态非零或块层 RO 均不能通过。
- 总量/空闲字节 = 对应簇数 × 每簇扇区 × 每扇区字节，不使用 DriveInfo.blockSize 或 allocationUnit。要求 `free ≤ total`、总簇数非零、字节数不溢出 u64 且簇区不超过整盘容量；空闲为 0 会报告 0，不代表有录制空间。
- 保守诊断策略：指针非零且 8 字节对齐，逻辑块 512..4096 字节且等于卷扇区，整盘按逻辑块对齐，物理块不小于逻辑块，块大小和每簇扇区数为 2 的幂，簇 ≤32 MiB。这些限制不是原厂枚举。除采样时间外全部字段须稳定，包括三段 HEX 的未解释字节；变化不等同于已证实换盘。
