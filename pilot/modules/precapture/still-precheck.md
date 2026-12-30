# FX30 6.01 照片预拍测试：卡上自动记录 / SDB 单次观察

两种方式都只观察原厂拍摄，不触发快门、截留 RAW 或更改 AP/CP 设置。卡上记录版会在拍摄后写诊断日志。**不是已能保存预拍成片的版本。**

## 卡上自动记录（本次 G 盘部署）

本机 `pilot/local/modules/precapture/tests/v2/card/pilot_precapture.so`，49,616 字节，SHA-256 `ae0a9c3eb733b426db80a7dd4d306a9c57422c9ee357f5ce79e7512358e80784`。WSL 相机 sysroot 环境下 `PILOT_PHOTO_TRACE=1 bash pilot/modules/precapture/build.sh /tmp/pilot_precapture.so`，仅诊断构建启动线程，普通构建默认关闭。已在 G 盘现有同名位置替换、更新单行 SHA256SUMS 并回读验证。v1 备份在 `pilot/local/device/backups/precapture/v1/run_001/`。最初原件和当时校验清单在本机 `pilot/local/device/backups/precapture/original/run_001/`，回退只恢复同名 SO 与对应校验行，保留其余文件的后续变动。

安全弹出卡，重新加载 Pilot，照片模式、电子快门、Hi+、压缩 RAW+JPEG，**不用开预拍开关或 SDB**。一次半按约 1 秒、全按约 1 秒、完全松开。等写卡灯灭后再等几秒。拍摄本身会按原厂设置写照片。日志：

- `pilot/log.txt` 搜 `PRETRACE READY v=2` 确认加载，`PRETRACE END` 为单次汇总。`full` 是观察到 CAP 置位的次数；`B` 与 `Bfull` 是有效联合采样数与其中全按采样数。`lastSeqID/ContCnt/ExpCnt` 是最后有效采样值，可能属于上次序列，**不是出片张数**。`B=0` 表示没有联合证据，`detail=0` 表示明细追加成功。
- `pilot/modules/pilot_precapture/burst.log` 按 `BEGIN start_us` 对应汇总，行内时间为相对微秒。`KEY` 是独立双读触点（HALF/FULL/RELEASE），不依赖 AP 的 S2 同步更新。`A` 是时间、LOCK、CAP、AF、S2、来源、许可、两项拍摄状态、RAW 分配和归还、两卡待写，或错误标签。`B` 同下方 SDB 的 B 行，**只一个时间戳**，后接键掩码、序列、计数、队列等。`GAP`、`GAP_B`、`UNSYNC` 为缺口或未同步观测，不补推；`AP_ONLY` 或 `CP_UNVERIFIED` 时没有 CP 证据。轮询可能漏掉很短的按键。
- 启动后最多接收 30 分钟或 32 组，连续按键可能合并。单组 32 KiB，超限看 `dropped`。完全松开且观察到待机、账本和写卡状态空闲 600 ms 后才落盘。未回空闲、单组超过 90 秒、提前关机或断卡可能丢失；写失败停止。只读取固定元数据，不访问图像内容。

本地 10 组 C 测试及 photo ASan/UBSan 通过。`pilot/local/modules/precapture/research/replay_card_v2.py` 用 Unicorn 运行最终 AArch64 模块的初始化和采样线程，模拟 SDK、时钟及日志，以本机 AP/CP 原件提供指纹；覆盖 13 次计数递增、直接全按、仅半按、CP 不符、REC 短时未知、日志写失败、pseudo 延迟、松开后序列切换及阶段队列变化。`card/sim-*.txt` 不是机身记录。尚未实机验收。

### v2 读数与复核

- `P us pending writing`：原厂 pseudo 路径独立双读。两张卡不忙但这一项仍忙时，不允许交接、确认排空或落日志。`GAP_P` 不算有效读数。
- `Q us keys SeqID ContCnt ExpCnt`：两遍序列相同、键与录像状态通过，但其它字段变化，仍记 `GAP_B`，不推导 RAW 归属。`lastFull` 只更新全按期间的 `SeqID/ContCnt/ExpCnt`；`Bfull + Qfull` 为零时无此证据。`lastSeqID` 仍是最后一条 B 的值。
- `python -B pilot/tools/photo_card_trace.py G:/pilot/modules/pilot_precapture/burst.log` 离线读 v1/v2。`closed` 只代表有松开及匹配的结尾且没因容量丢行，另看 `gaps`。`raw_before_full` 为首次 CAP 前半按 B 的 `[us, alloc, free]` 变化。`sequences` 只使用全按的 B/Q，`first/last` 为 `[us, ContCnt, ExpCnt]`，换组、回退或按键改变不合计。旧计数不是新曝光。
- `python -B pilot/tools/photo_ap_static.py qemu/firmware/rootfs/usr/lib/appFw.so --symbols pilot/local/analysis/ap/fx30_601/symbols.sqlite3` 比对 AP 原件描述符、符号库和四个调用点。见[AP 交接分析](still-ap-flow.md)。

## SDB 单次观察（独立方式）

基线 `c1191ab` 加本地改动。不要将 `fx30_precheck.so` 加入启动清单或用它覆盖 `pilot_precapture.so`。以下为独立 SDB 方案，不需要卡上自动记录版。

## 产物与本地模拟

本机 `pilot/local/modules/precapture/tests/v2/`（忽略目录，入口仍是上一级的 `run.py`），两个文件均为 AArch64，GLIBC 2.17：

| 文件 | 用途 | SHA-256 |
|---|---|---|
| `fx30_precheck.so` | 一次性探针；唯一导出 `sdb_probe_main` | `0cc5aafa3a9a4685c1215a59fc90a9668b0f887d2e424e67c9a2a1ce90f273ba` |
| `pilot_precapture.so` | 普通控制器构建，无自动日志，非此次卡上版本 | `739c10cca75272bd7873f4cd5ccd9748c92d638372313251e8937d88f9bd6c3c` |

构建诊断：在 WSL 设置 `PILOT_A6700_SYSROOT` 指向已验证的相机库根目录，运行 `bash pilot/tools/build-photo-probe.sh`。源码 [入口](../../tools/photo_tact_probe.c)、[DMM 只读观察](../../tools/photo_dmm_probe.h)。本机 `pilot/local/modules/precapture/research/replay_precheck_v2.py` 在 Unicorn 下执行生成的 AArch64 诊断 SO，模拟 SDK、时钟、libc 与动态数据，getter 和 CP 指纹来自本地原件。历史 `sim-*.txt` 不是实拍记录；新输出在 `modules/precapture/results/replay_precheck_v2/run_NNN/`。已覆盖正常周期、只有半按、录像未知、空闲检查、延迟计数、表基址不符和非法参数。另见[原始 CP 指令回放和控制器测试](still-shift.md)。

## 白天真机（本轮未执行）

1. 仅限项目已配对的 FX30 6.01，照片待机、电子快门、Hi+、压缩 RAW+JPEG、快门 AF 开，双卡无访问、无未清登记。电量及卡空间足够。先松开所有按键。仅在明确开始实测后通过授权 SDB 使用本机 `run.py`。不带参数只校验本地 SHA，不联网。显式 `--run` 需要 `SDB_TOKEN`，分别独立执行，每次先做 `capture_plan`、CP 身份和 STBY 检查；不通过就停止，不自动重试。
2. `--run stage` 检查空闲；`--run pool` 在待机比较两次固定范围的 DMM 单元元数据，不追踪任何指针。`U` 行依次为槽索引、十六进制类型、分配序号、代号、状态、分配引用、打开数、延迟数、extent 数。只报告非零状态的 `50504/50505/5056e`，超过 64 条拒绝。**不是池容量或现存照片数。**
3. 前两步通过后 `--run burst`。发送后等约 2 秒，一次半按保持约 1 秒 → 短全按 → 完全松开，等相机写完。全按会按原厂设置正常拍照写卡。最多等首按 75 秒，首按后观测最多 10 秒。若希望比较拍后单元，可在全部通过、回到待机后再单独运行 `pool`，不能将相同槽号视为同一代。SDB 的 RUNSO 临时文件在 tmpfs，调用结束卸载，关机后清理，不安装启动模块。
4. 普通行见 [触点记录](still-input.md)。`B` 行 = 起止微秒、键掩码、SeqID、分类、ContCnt、ExpCnt、共享回调值、两卡写入、编码、登记、三个 `等待/活动/占用`（Stage 4/5/6）、RAW 分配/总归还/CP 归还/MP 归还、首张等待。掩码 16 为半按，32 为全按，48 为同时。只取一致双读，不是原子采样。`GAP_*` 丢弃，不能补推帧。`HALF_ONLY`、`INCOMPLETE`、`END_UNVERIFIED`、`REC_UNKNOWN_*` 等非 `END` 表示未取得完整对照，应停下保留日志。`END` 只表示观察结束，不证明真实留帧、文件配对或底层引用全部释放。

诊断不写相机参数、内存或媒体，不发拍摄命令。它不能证明两个独立任务对同一工作项已全部用完。下一步仍需获得同一主图的逐帧归属及回收证据，并验证 S1 不写卡、S2 前已消失画面的 ARW+JPEG 实际出片。
