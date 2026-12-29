# FX30 6.01：libmpr 录像收尾、写入结果与 SIDB 通知

2026-12-29，Pilot 离线静态取证。未运行固件、未连接相机。与 [录像状态和码流所有权](rec-evidence.md) 配套。下文默认地址为 `libmpr.so` ELF VA，不是进程绝对地址；其他库显式标出。`+数字` 为十进制字节偏移，`+0x…` 为十六进制。私有函数按指令、重定位和调用点识别，不沿用 objdump 的最近导出名。

**结论：找到原厂停录后成品发现路径，未找到安全的实时 ES 订阅接口。** 同槽正常路径先排 MP4 收尾，再排 SIDB 更新，最后取该槽累计的错误状态发 `MovieWriteFinished`。这不是三个步骤的原子成功确认。SIDB 多播只报记录变化，不带写入结果或文件字节。不能据此开放 `USB SSD Record`，也不能用于待机预录。

## 1. 两组 ID、Writer 与流号

- `IntegRecordMovieInit 0xd6004`：`0xd608c–0xd60d8` 从 1 起，主 ID 写 `RecMngInfo+8`，代理 ID 加 4 写 `+328`，两个 writer 指针在 `+16/+336`。`0xd612c–0xd613c` 步长 `0x1ac0`，四项。主 **1–4**、代理 **5–8** 是管理项分配的消费者 ID，不是槽号；`0xcda64–0xcda94` 按有效标志和 `+640` 槽号查项。
- `RecStart 0xdca20` 调 `SetRecSequenceInfo 0xd56b4`。`0xd5718–0xd5738` 清 `MovieRecInfo+0x9d8/+0x9e8` 各 16 B；`0xd5754–0xd580c` 按数量取项，复制主 ID，代理启用时才置管理项 `+320` 并复制代理 ID，槽号另存。
- `EnqueueExecReady 0xd76f0` 的消息体从 `fp+0x60` 起。`0xd7950–0xd797c` 写初始化标志 `+0x8e18` 和两组 `+0x8e1c/+0x8e2c`。初始 `0xdc808–0xdc818` 传 1，后续 `0xda2d8–0xda2dc`、`0xda394–0xda398` 传 0。`0xdb150` 门控，`0xdb17c/0xdb190` 调 `0xdb044` 按 `[x1,x2)` 分配、复制 u32 向量，`0xdb19c` 调 `Codec::SetBufferInfo`，随后释放临时向量。每组四项，`0x2839e4–0x283a30` 建表不跳过零。**不是追加订阅**；零填充不代表空闲消费者。另有 `0xdb21c` 重置编码指针。

| 链路 | 主流 | 代理流 |
|---|---|---|
| Ready → 属性 `+4` | `0xdb460 → 0xca944`，`0xcaa78` 写 0 | `0xdb5f4 → 0xcabfc`，`0xcad38–0xcad3c` 写 1 |
| 管理项路径 → 属性 `+8` | `+0x284`，`0xcaad8–0xcaaf4` | `+0x38a`，`0xcad98–0xcadac` |
| 包构造，槽号 `+0`、ID `+4`、属性 `+0x10` | `0xdb76c–0xdb794` | `0xdbaa4–0xdbac8` |
| 投递 | `0xdb970–0xdb978` | `0xdbcfc–0xdbd04` |

`0x11b48c` 路径投递 `0x10000000`，`0x11d200–0x11d240` 复制 `0x540` B 到 `writer+0x430`。因此 `+0x430` 是槽号、`+0x434` 是用户 ID、`+0x444` 是流号（**0 主、1 代理**）、`+0x448` 是本路路径。视频 `0x11e010–0x11e01c`、音频 `0x11e59c–0x11e5b0` 读表实参吻合。读表会改变位置；`0xd6078` 注册的 Codec 回调在 `0x27dd34` 覆盖单指针 `0x3b4ee0`。两者都不是旁路。

## 2. 关键顺序：StopCmp 不是文件已关

以下是同槽、任务均正常入队并由对应 worker 处理时的顺序，不是跨槽时序保证。

1. **先排收尾。** Writer `0x1202b8` 调 `VpgManager::StopWrite`，`0x1204b0–0x1204ec` 复制本路路径及两个工作路径。`0x1204f0–0x120504` 以 `writer+1072` 槽号调 `0x1169fc`，后者 `0x116a2c–0x116a50` 将 `0x488` B 复制至任务 `+0x10`，经 GOT `0x2fa188 → 0x118118` 指定收尾函数并入队。
2. **再报 Writer 停止。** `0x120b24–0x120b40` 通过 writer 回调传 `w1=0x40000001, w2=0`，没有等待上述任务返回。`0xda7ec–0xda804 → RecvWriterEvtStopCmp 0xda3b4` 按 ID 区分两路，分别写管理项 `+24/+344` 及到达标志 `+28/+348`。`0xda560–0xda574` 要求主路到达，启用代理时还等代理，之后 `0xda730 → ProcessWriterEvtStopCmp 0xd9aa0`。这只证明回调到达，不能把 `w2=0` 当最终写入结果。
3. **排记录与完成任务。** `0xd9e64` 先清 ID，`0xd9e90` 调 `sidb::IssueUniqueId`；失败有日志并可继续，不能假定 ID 有效。`0xd9f48–0xd9f60 → 0xd29f0` 排 `FileQueueStopCmp`。按分支 `0xda12c` 或 `0xda220 → 0xd2f80` 排 `FileQueueStreamWriteCmp`，并非所有分支都有两项。`0xda020` 的 `MovieRecStopped` 又是独立事件。
4. **为何可按槽排序。** 三处 `0x116a50/0xd2e10/0xd301c` 均调 `0x942d0`。`0xab444` 初始化任务 `+4=0`；`0x942e0–0x94334` 此时按任务首字槽号选 deque，非零才选 4。`0x94350–0x943b4` 拷贝任务及 `+5592` 函数指针、推进尾部并唤醒；`0x94780–0x947b0` 取队首，`0x94828–0x94834` 以**整个任务**为参数调用，返回后 `0x94838–0x94868` 才推进队首。后两项 GOT `0x2f9840 → 0xd3ce0`、`0x2fa728 → 0xd96c4`。队列顺序不等于文件系统持久化屏障。

### 真正的文件收尾在哪

`0x118118` 的任务路径 `+0x50/+0x156/+0x25c` 分别来自 writer `+0x448/+0x9c0/+0xac6`。这使主/代理路径能与管理项和下文 SIDB 记录交叉核对。该路径可见：

- `0x1182fc` 先调关闭助手；`0x11839c–0x1183b4` 打开工作路径 `+0x25c`，`0x1184d4` 再关；`0x11860c–0x118618` 调 `Fsys_Combine(+0x156,+0x25c)`。
- `0x118660–0x11867c` 以 `+0x50` 和标志 `0xe` 调 `0x2282ac`（`0x2282f8 Fsys_Open`）。`0x118b18–0x118b64` 调 `0x227c18` 并处理非零结果。**关闭后仍有 `0x118b78 Fsys_Combine(+0x50,+0x156)`**；失败 `0x118bb4–0x118bbc` 记 2。故单独观察最后一次 Close 也过早。此处只列参数顺序，不假定 Combine 的原子性或落盘保证。
- `0x227c18` 检查对象 `+16` 句柄与 `+24` 标志；写路径可见 `0x227c68 Fsys_Flush`、`0x227c8c Fsys_Close`，错误转换 `0x227c7c/0x227ca0`，另有 `0x227d2c` 清理关闭。空句柄等分支可返回 0；并非每次 Close 的原始返回值都透传。
- 不要混同 `FileQueueStopCmp` 内 `0xd3ec0/0xd3f44/0xd3f6c` 的三次 Close：对应打开的是任务 `+0x21c/+0x428/+0x52e`，不同于电影路径 `+0x10/+0x116`。

## 3. MovieWriteFinished.result 究竟来自哪里

**按槽共享的错误项快照，不是 Writer 停止参数、SIDB 返回值或单次 Close 返回值。**

- `MovieRecInfo+2632` 在 `0xd7984–0xd798c` 进 Ready 消息 `+0x8e40`。`0xdb224–0xdb238` 用槽号和创建标志 1 调 `0xfc074`；该助手在四个步长 `0x60` 的项中按有效字节和 `+4` 槽号查找。主、代理包 `0xdb8dc–0xdb8e0/0xdbc64–0xdbc68` 都取同一个 `fp+224` 指针，写包 `+1304`，即 `writer+2376`。`0x11d240` 取到 x28，`0x1202bc` 存于 `fp+6296`，相对源 `fp+5384` 为 912，再加任务头 16 即 `+928`。
- `0x118344/0x11851c/0x118b64` 将关闭助手的非零结果、`0x11865c/0x118bbc` 将 Combine 失败写入该项。`0xfc168` 在锁内检查有效位，`0xfc264` 直接写 `item+8`，可覆盖旧值，并非首错锁存。`0xd3d64–0xd3db4` 还会因 `Fsys_GetDriveInfo` 失败或检查字段等于 `0x40` 写 `0xb` 并绕过更新。不能据此区分主/代理哪路出错。
- `0xd2fd4` 先将基址加 `0x48`，故 `0xd3008` 的 `+2560` 仍是 `MovieRecInfo+2632`。流完成任务 `+16` 为 ID、`+20` 为传入的 int、`+24` 为错误表指针、`+32` 为 16 B UserData。`0xd983c–0xd9850` **不取 `+20`**，而用 `+24` 和槽号以创建标志 0 查项，再由 `0xfc320` 锁内读 `item+8`，空指针返回 2。`0xd9878` 将槽映射到 mediaId，`0xd9880 → 0xd9510` 以第三参传结果；`0xd9598 → 0xcb488–0xcb490` 放入事件 `+4`。
- `0xd97b4 Fsys_ExitMovieRec` 是有条件的；非零路径记录日志再汇合，不直接作为 result。`0xd9888` 清流缓冲使用标志。`0xd97a4–0xd97ac` 汇总记录计数，`0xd988c–0xd9890` 总数大于 1 时跳过本次全部完成通知。`0xd98b8 → 0xd9600` 传表指针，`0xcb564 → 0xfc3a0` 再遍历四个 `+8` 值取首个非零，非单条结果副本。

| 事件 | 组包与发出 | 从偏移 0 起的字段 |
|---|---|---|
| `0x1009 MovieWriteFinished` | `0xcb440–0xcb4b8` | 32 B：u32 event、i32 result、u32 mediaId、u32 uniqueId、16 B UserData |
| `0x100a AllMovieWriteFinished` | `0xcb508–0xcb580` | 8 B：u32 event、i32 result，无文件身份 |

两者都可以报错。`0xb4650–0xb46a0` 对应单回调指针 `0x373318/0x373370`，不能替换；`GetIssueEvent 0xb4420 → 0xb42bc` 在 `0xb4308–0xb4320` 推进或释放队首，不能旁读。

### 记录更新为何不是成功保证

`0xd2a78` 将 ID 保存至任务 `+5564`；`0xd3f9c` 传任务 `+16` 作为 `movie_stopCmp_t`，故 `0xd3108–0xd3110` 从 `+5548` 取同一 ID 放入 `recordInfo+4`。`0xd3fc8 → UpdateMovieContentsForSidb 0xd3068` 先 Stat，`0xd34cc–0xd34e4` 调 `sidb::Update(mediaId, record, true, false)`。`0x2902fc–0x29030c` 标记待刷区并按最后一参跳过直接通知。Stat/Update 失败有日志返回路径（`0xd3300–0xd3338`、`0xd34e8–0xd3518`）。调用方 `0xd3fcc` 随即覆盖 w0，按另一个标志决定是否 `0xd3ff8 sidb::Flush`；Flush 非零也有日志路径 `0xd3ffc–0xd4034`。这些路径未见把相应返回值传给 `0xfc168`。所以即使单条 result 为 0，也不能反推记录已更新、已刷盘或成片可读。

## 4. SIDB 订阅生命周期与原厂实际消费者

`0xcb4b8 SetIssueEvent` 返回后，`0xcb4bc–0xcb4cc` 不检查 result 就调 `sidb::NotifyChangeEvent(mediaId, uniqueId, 1, 0, true)`。这是**调用顺序**，不是两个线程的送达顺序。`0x289a60` 内仍检查槽、ID 低 17 位、位图和类型，可能不投递。`0x286b38`、`0x289b90–0x289ba4`、`0x287eac–0x287eb8` 可复核 24 B 通知入独立 deque：

| 字节偏移 | 0 | 4 | 8 | 12 | 16 | 20 |
|---|---|---|---|---|---|---|
| u32 | 初始化 0 | mediaId | ChangedType 1 | ContentType 4（电影） | ChangedParamType 0 | 完整 uniqueId |

`0xd30f8–0xd3104` 和 `0x287134–0x287154` 对照电影类型。照片写库 `0xde868` 同样传 `(1,0,true)`，不能只看变更类型；也不能把 mediaId 当物理槽号。即使过滤电影，仍没有 result 或全部完成保证。

- **启动时常驻消费者已定位。** `appFw.so 0x2e60c80` 构造 `initParam`，`0x2e60cb8–0x2e60cc4` 将回调 `0x2e55364` 放入首字段并调 `sidb::Init@plt 0x1591fe0`。`libmpr 0x293b68–0x293b7c` 非空则直接 push_back，早于 `0x293e40–0x293e54` 创建 SIDB 线程（GOT `0x2f9b20 → 0x285e84`）。`appFw.so 0x2e55398–0x2e553e0` 申请 20 B 消息，写 `0x1a0`，从通知 `+4/+20` 复制 mediaId 和 ID，`+8` 为 1 时将消息 `+12` 置 0，交 `0x2a7865c`。这条变更分支没有复制电影类型或写入结果；不能将 `0x1a0` 等同于 `0x1009`。
- **动态增删是另一条路径。** `libInfraRemote.so` 的 `MtpwObjectManager::CheckRoothandle` 在 `0xcf1b0` 创建根句柄后 `0xcf1c8` 调 regNotify，重检/换存储 `0xcf01c/0xcf100`、`EndDisclose 0xcd280`、`InvalidHandle 0xd0370` 等处调 unregNotify。`0xd69d8/0xd6a24` 分别调用 Set/Clear，传入同一 `0xd5b9c`，本样本为裸 `ret`。这是注册配对用例，不是可靠的成片消费者或模块卸载样例。
- **并发阻塞。** `SetCallbackFunc 0x2909e0` 和 `ClearCallbackFunc 0x288054` 各持五把写锁，按函数地址查重/移除；`0x290a84` 重复返回 `0x403`，`0x290a98` 追加，`0x288110–0x288124` 移位缩短。`sidb::Thread 0x285eb4` 持 deque mutex，`0x285ee8–0x285f20` 复制当前通知后直接遍历 `gp_evtRecordChangedFunc_vec`（GOT `0x2fad50 → 0x3d3d40`），`0x285f1c` 调用后才继续遍历、弹出并解锁。未见同组 rwlock 或等待回调退场的屏障。不能认定运行中增删、回调内解绑、Clear 后立即卸载安全。不要在回调里查库、做文件 I/O 或持有传入引用。

## 5. 非消费候选：停录后按身份查成品

`sidb::Select(mediaId, uniqueId, recordInfo*, bool) 0x28ba8c`：`0x28bb48–0x28bc20` 可见读锁、有效性检查、记录转换与解锁。`libInfraRemote.so getMovieProfile 0xd7834` 清记录后 `0xd789c` 调 Select（末参 true），`0xd78f4–0xd7910` 检查主路径标志并取路径。以下只是本样本字段证据，不是完整 C++ ABI：

| recordInfo | 主 | 代理 | 证据（libmpr） |
|---|---|---|---|
| 有效标志 / 路径 | `+0xc0 / +0xc1` | `+0x3d5 / +0x3d6` | `0xd32d0–0xd32e8`、`0xd338c–0xd33a8`，两次 strncpy 上限 `0x105` |
| Stat 后大小 | `+0x4e0` | `+0x4e8` | `0xd32fc/0xd3368`、`0xd33bc/0xd33f4` |

`0xd2a80–0xd2ac0` 将管理项 `+0x284` 起路径组复制到任务 `+0x10`；`0xd2bc8/0xd2d38/0xd2d4c–0xd2d50` 将代理开关写到 `movie_stopCmp_t+0x1594`，`0xd338c` 据此决定是否处理第二条路径。不要按文件名推导代理。`libInfraRemote.so 0xd780c` 有 Stat，`0xd1318/0xd4100` 有 Open 标志 1，`0xd1440/0xd4254` 有 Read；`libmpr 0xf5f74–0xf5fe8`、`0xf4c84` 可核对只读路径。文件队列有等待，不能在 SIDB 线程调用。

**最小下一步（仍离线）：** 从 `appFw.so 0x2a7865c` 追 `0x1a0` 的分发及独立的 `0x1009` 原厂消费者，找可按 `(mediaId, 完整 uniqueId)` 对账且不替换回调、不出队的已发布快照。若找不到，停在候选阶段。即便取得成功结果，仍需独立核对介质身份、Select 记录、路径边界、文件稳定大小和 MP4 完整性；USB Host、盘身份和可写挂载另行验证。

## 复核基线

`qemu/output/dbg15/lib/` 离线样本 SHA-256：

```text
2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce  libmpr.so
72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883  appFw.so
75a15f15c0eac786ac6b73456d6d1ca5ecd9832d7962a1025ea8c78d75755b56  libInfraRemote.so
```

私有反汇编 `pilot/local/usb-cp-20261229-205756/{mpr,mprnames}`、`pilot/local/mpr-follow/remote.asm`。也可在仓库根目录用 WSL 的 AArch64 binutils 只读复核，不加载目标库：

```sh
L=qemu/output/dbg15/lib
aarch64-linux-gnu-readelf -rW "$L/libmpr.so" | grep -E '2fa188|2f9840|2fa728|2f9b20|2fad50'
aarch64-linux-gnu-objdump -dC --start-address=0x118600 --stop-address=0x118bc0 "$L/libmpr.so"
aarch64-linux-gnu-objdump -dC --start-address=0xd983c --stop-address=0xd98bc "$L/libmpr.so"
aarch64-linux-gnu-objdump -dC --start-address=0x2e55364 --stop-address=0x2e55408 "$L/appFw.so"
```
