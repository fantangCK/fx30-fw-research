# FX30 6.01｜USB MSC 节点、Fsys 与 MediaCommon 的所有权边界

2026-12-29，离线静态核查。以下地址均为对应 ELF 的十六进制 VA，不是运行时地址。设备号和字段偏移用十进制。未执行样本、未接触设备。

**结论：USB Host 原厂路径有明确的整盘设备号白名单，不是根据插入顺序猜盘。真实驱动分支按全路径匹配并尝试读写打开整盘。既不能把原厂 open 当只读探针，也不能以未见 O_EXCL 推断 Pilot 可以并写。** 下列两条链以同名节点交叉印证，尚未证明某次 USB 通知必然触发 Fsys 打开或挂载。

## 1. USB 侧：从事件中的两整数到节点名

`libInfraUsbCmn.so` 的动态符号 `node_tbl` 位于 `35558`，大小 112 字节：6 项加全零结束项，每项两个 32 位数和一个重定位后的路径指针。`CUsbHostStorage::mes_sendEvent` 在 `1ba48–1ba7c` 取消息载荷前两字，经 GOT `32d18 → node_tbl`，逐项同时比较；不是只看 `/dev/sd` 前缀。数值与 Linux major:minor 对应。下表列的是各库的**表项起点**，不是字符串地址。

| major:minor | 节点 | UsbCmn | Fsys | MediaCommon 真实表 | 真实表 open 槽 |
|---|---|---|---|---|---|
| 8:0 | `/dev/sda` | 35578 | b3a50 | 6f018 | 6f030 |
| 8:16 | `/dev/sdb` | 35588 | b3a78 | 6f038 | 6f050 |
| 8:32 | `/dev/sdc` | 35598 | b3aa0 | 6f058 | 6f070 |
| 8:48 | `/dev/sdd` | 355a8 | b3ac8 | 6f078 | 6f090 |

- 另两项是 `35558/35568` 的 `11:0/11:1 → /dev/sr0/sr1`。未命中表尾时 `1bbb0` 对 major 11 有特判，不能外推给 8。该表没有 `8:1` 等分区或 `8:64`；这不是 Linux 本身的枚举上限。也没有 SSD/HDD/优盘介质鉴别或固定端口、序列号绑定。
- `JudgeNodeRegistNotify` (`1b95c–1b9b4`) 要求对象 `+272` 计数为正；命中 major 8 即将表中路径存到 `+264`，清计数并返回真。`1ba94–1bab4` 传事件 0、该路径及长度。反向分支 `1bae8–1bb24,1bbc0–1bbe4` 再比设备号和已选路径指针，匹配才发事件 1；另见 `1bb38 notify_delete_ok`。通知不是 fd 释放回执。
- 回调表 `355d8..355f8` 各槽重定位到 `1bf10`，其跳表 `1d430` 将 0/1 转为通知 1/2，`1bf94–1bfa0` 调注册回调。`libInfraUsbHostStorage.so` 在 `38ec–38fc` 经 GOT `16fa0` 把 `funcHostMscIfCb` 交给 `usbhmscif_init`；`4974–4994` 转到 `hostMscIfCb`。通知 1 分支取路径及长度，`4574–461c` 比前 7 字节：`/dev/sr` 用 `0x1000`，`/dev/sd` 用 `0x1001`，均调用 `MediaConfig_GetMediaId(类型,0)`，再将原路径、返回 ID 和类型送 `SetStorageInfo` (`4ef4–4f14` 保存)。**类型不是 media ID，也不是盘符索引。** `usbgmscif_setReadOnly` 属 gadget，不能解释 host 打开方式。

## 2. Fsys → MediaCommon：不是看到字符串就一定打开

`InfraFsys.sym` 显示 `mcmn_drv_open/close` 为 U；`libInfraMediaCommon.so` 导出 `1a148/1a8c0`。Fsys 的 DT_NEEDED 未直接列该库，以下是样本符号匹配，不是实测动态绑定。Fsys 四项 RELATIVE 加数依次为 `9cb63/9cb6c/9cb75/9cb7e`。`InfraFsys.dis` 的 `fsysDepMCmn_Open` 在 `50488–504c0` 取上下文，检查 `+2` 半字，零分支传表项首指针、`w1=0`、上下文 `+8` 输出槽。另有 `5240c` 调点。**这个 0 不是 Linux O_RDONLY。**

- `mcmn_drv_mod_init` `2ee1c–2ee4c` 读取参数 `0x69`；`mcmn_param_getul` `46c54–46c64` 的描述表 `6c638 + 0x69 × 32 = 6d358 → 55c1c`，名为 `EXISTMEDIADRIVER`。非零分支 `2eefc–2ef0c` 选择 `6e838`、75 项；零分支 `2ee78–2ee88` 选择 `6f198`、68 项。后者同名 sd 四项自 `6f8d8` 起，`+24` 指向 `mcmn_drv_dummy_open`，**不能混用**。未断言运行时参数值。
- `1a218–1a224` 调 `mcmn_drv_mod_getdevinfo` (`2f15c–2f1b8`)，按 32 字节步长 `strcmp` 全名查找。`1a580` 将表项存入设备控制块 `+104`；`1a2f4 → 196a0`，`197b4–197bc` 检查 `+120` 计数，已有引用跳到 `19938` 增计数；首次路径 `19878/19900` 从项 `+24` 取函数并间接调用。上表四槽的 `R_AARCH64_ABS64` 均为 `mcmn_drv_scsi_open`。成功输出的是上层句柄 (`1a628`)，非裸 fd。
- `3e564–3e580` 从控制块 `+104` 指向项的首字直接取路径，`open64(path,0x90002)`，fd 存 `+152`。按本地 AArch64 `asm/fcntl.h`、`asm-generic/fcntl.h` 为 `O_CLOEXEC | O_DIRECT | O_RDWR`。仅当返回 -1 且 errno 30 (`EROFS`) 时，`3e588–3e5a4` 对同一路径以 `0x90000` 重试（只读，保留前两标志）。无拼接分区号、无 O_EXCL，O_DIRECT 不是独占。未见 EACCES/EBUSY 同样降级。
- `3e6cc → mcmn_drv_default_getsizero`：`253f0/25470/254d4` 的 ioctl 为 `0x1268 BLKSSZGET`、`0x80081272 BLKGETSIZE64`、`0x125e BLKROGET`（本地 `linux/fs.h`）。`25534–25550` 计算扇区数并回传只读状态；`3e6dc–3e6f4` 将非零/零分别编码为控制块 `+164` 的 `0x10001/1`。块设备只读位、fd 访问模式、文件系统挂载权限是三件事。

## 3. 所有权、释放与 Pilot 判定

- `1a2e4/1a308` 和 `1a95c/1a974` 进入/离开内部同步；`18e04/18f08` 转 `mcmn_drv_exclacs_lock/unlock`。`28520–28534` 按索引检查，`28574/285f4` 可进入 pthread 互斥/条件等待。`libInfraMediaMount.so` 另有 `9e14` open、`9b68/9ed0/a9d0` close，以及 `SetExclAcsId/ClrExclAcsId` 在 `a7a0/a870` 调 `mcmn_drv_setexclacsid/clrexclacsid`。这是原厂内部仲裁证据，不证明每次 USB 都设置 ID、锁跨进程生效或 Linux 向 Pilot 授予所有权。
- Fsys `4ef4c–4ef80` 可见电源模式调用、注销回调、close 与清句柄；`508d0/50928` 亦有清理。MediaCommon `1a964 → close_sub 1a660 → 1a7f4 → 19338`：`19368–19384` 仅计数为 1 时调用 `+1752`，普通减计数在 `19400–1940c`。SCSI `3e7a4–3e7ac` 安装 `3e4bc`，后者 `3e4cc` 调 `default_release`，成功后释放私有块。`233f0–23404` 对非 -1 fd 调 `close` 后置 -1，未检查其返回值。另有打开失败清理 `3e7d0`。`3e464` 的 fsync 是另一槽 `+1816`，不能据此承诺每次 close 均刷盘。
- **保守策略**：只把表项视作整盘候选。需独立证明 USB 拓扑、当前设备实例、分区父子关系、挂载及原厂服务的交接。仅有节点存在、HostStorage 通知、单个 Fsys close 成功或未见 Linux mount，都不能证明最后引用已释放。证据不全时拒绝接管、裸写、卸载或断电；本次未证明原厂外录支持、挂载点、实际选盘或安全移除完成事件。

## 复核材料

`pilot/local/usb-cp-20261229-205756/InfraFsys.{dis,sym}`；`qemu/output/dbg15/lib/libInfra*.so`，使用 `readelf -Ws/-rW/-d`、AArch64 `objdump -d/-s` 与 `strings -tx` 交叉核对。下列为样本 SHA-256：

```text
Fsys            ec0dcdfa2bd0bb9236137821ecd620ea4c726adc4b5455da9ced25287f158651
MediaCommon     1ddec7e4d903eaca7cdc7901936b99a9bf97bc52f67259cd3ebb3ee60620b40b
MediaMount      33b4c61c39f724e08e1bc4d07fd505a799ee37a9c1f37a43fffc7c2c9c8f75ad
UsbCmn          ee813cf882deb556672482874d232444c0d6cfa8aa91f8d2b1aa4c317cdcbaf6
UsbHostStorage  58675a70aeed2d271badfd5f617fa3dcac8d5f2be407fb6b39a5d9c9e622781a
```

## 4. 追加：FX30 原始 BK4 两个 bank 均选择真实 SCSI（离线条件判定）

**原始种子中 `EXISTMEDIADRIVER = 1`，不是 dummy。** 这是参数成功加载并走普通初始化时的结论，不是当前真机或某次进程的读回。无需执行任何原厂函数。

- `libInfraMediaCommon.so` 的 `6d358`（文件 `5d358`）按小端拆分：名称 `55c1c`，`+8` flags `0x12`，`+12` 字节 `57 00 d5 00` 即 Backup ID **`0x00D50057`**，`+16` 默认整数 **0**。`46bf8–46c38`、`46c80–46c9c` 证明为无符号单字节；不是把参数序号 `0x69` 直接当 Backup ID。
- 只读解析 `/root/fx30/fx30-qemu/runtime/analysis/menu-root/seed-setting/Backup.bin.orig`，SHA-256 `e92ace0c72d9720691c3a997d02bc12f25982bcddfd0813dbb5ff580826656a6`。按 BK4 各 bank 的 `+0x100 + 6*0xd5` 读 count/first，再按 `+0x100 + 6*ns + 6*(first+0x57)` 取属性记录。两个 bank 的 `ns=819`，记录前两字节为属性，后四字节高 8 位为长度、低 24 位为 bank 内偏移。下表地址均为文件绝对偏移。两 bank 按声明范围跳过 `+0x20..23` 的字节累加校验均与存储值相符。

| bank 基址 | 校验值 | 记录位置 | 记录字节 | 值位置 | 值 |
|---|---|---|---|---|---|
| 0 | 018b144b | 189d0 | `00 00 a8 60 06 01` | 660a8 | `01` |
| d3000 | 0946fd32 | f7c52 | `00 00 80 04 06 01` | 133480 | `01` |

`16e84` 先调 `mcmn_param_init`，`47834–47864` 收集非零 Backup ID，`47914 → resetall`，`47734` 批读，失败可转逐项 `476c0/476e8` 检查长度并读。`47180–47254` 对本项保留成功读取的非零值；零值或逐项读取失败时取描述项默认 0。普通初始化 `16eb4 → 1f224 → 2ee30/2ee4c` 因此在原始值加载成功时进入 `2eedc` 真实表分支；**缺值、长度不匹配或读取失败不能按 1 推断**。`16e90` 的 SSB resume 另走 `mcmn_drv_resume_ssb`，不能假定重新选表。

若已有同版本静态内存快照，可直接按 ELF load bias 归一化 `72520` 的表指针并核对 `7250c` 的 32 位项数（`2ee80/88`、`2ef04/0c` 写，`2f174/7c` 读）：`6e838 + 75 项` 为真实表，`6f198 + 68 项` 为 dummy；零、混合或未完成重定位均不判定。本次没有用运行时快照。选表不证明设备存在、原厂持有或已释放，也不授予 Pilot 写权限。
