# FX30 6.01 · AP 静态成片交接：哪一步能对上回执

**已证：`RecordStill` 返回的 `(media_id, unique_id)` 是 AP 写完通知的实际匹配键。缺口：没有找到把 `capture_id` 带进这张回执表的字段。** 原厂另有连拍组收尾、逐文件异步写计数、逐媒体内容完成及全局清空通知，四者不是同一次提交。单卡同内容 RAW+JPEG 可以共用一个键和一个汇总结果，不能拆成两个独立成功回执。

范围：下述控制流仅离线读 AArch64 ELF，工作树基于 `9760f5a56baa`，有既存改动。接续 [缓冲审计](still-buffer-audit.md) 和 [存储审计](still-storage-audit.md)。下文 `A` / `M` 分别是以下文件的 ELF VA（不是运行时地址）；地址与偏移均十六进制。字段名按读写用途命名，不是 SDK ABI。未运行模拟器或改固件。另在真机待机只读核对两项状态，未观测实拍时序。

| `/root/fx30/fx30-qemu/runtime/analysis/` 下的输入 | SHA-256 |
|---|---|
| A `ui-originals/appFw.so` | `72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883` |
| M `menu-root/usr/lib/libmpr.so` | `2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce` |

## 1. 两个通知都携带编号，但普通写卡按队首交接

`S` = `sequence_still_record` 实例。A `2db5b20–2db5b44` 注册成片相关 delegate；A `2dc3bbc–2dc3c74` 从 `S+450` 队列取出种类与 payload 指针，按 `395ed2c` 的半字表分派，处理后释放 payload。下表区分 imaging 通知号和内部队列种类，不能混用。

| 输入到 AP | 真实读写链 |
|---|---|
| `1017` → cap data entry，队列 `7` | A `2e2d25c–2e2d2f4` 将原消息 `+14..+1f` 复制为 payload 前 `c` 字节，原 `u32 +8 → +c`，交给 `9688aa0`（注册写 `2e2aaac`）。`2dc3ca8 → 2dbf284`：`+c → S+c40`，前 `c` 字节另存 `S+c44`。正常分支 `2dbd5e0–2dbd610` 给 Capture 的是这前 `c` 字节和组参数，**不是** `+c` 的编号。 |
| `1006` → still info，队列 `9` | A `2e2cf40–48 → 2e2effc–2e2f11c` 分配 `74c` 字节，原 `u32 +c → payload+748`，交给 `9688948`（注册写 `2e2ae24`）。`2dc3d08 → 2dc2810` 先调用 RecordStill；`2dc2b18–20` 才把 `+748` 传给 `2dc2540`。 |

**找到了编号比较，消费者是 dummy image 请求。** `S+c50` 是步长 8 的 `{u32 state, u32 capture_id}` 队列（A `2dc0ce0–e8, 2dc0d4c–64, 2dc0dcc–d8`）。`2dbd500–524` 对状态 0 的请求调用 dummy capture 并写入 `{1,S+c40}`；`2dc25a0–2600` 要求状态 1 且 `entry+4 == still_info+748`，才调用 `2dc07b8` 的 dummy record 并移除该项。`2dc26a0–2710` 另有按状态补做的 flush。这个比较能定位 AP 的编号域，不能证明正常成片也按它索引，更不能等同 [CP ExposureID](still-cp-static.md)。

**普通路径的实际桥梁是 FIFO。** M `eb36c–380` 把 `recordStillParam_t *R` 放入 `mpr::fifo`（GOT `2fa9d8`）；`e9670–6a4` 取队首 `R` 与本次输入做 `_check_error`，`e994c–950` 弹出。`e2040–2084, e2100–210c` 以 `R+1a4+588*f` 的类型和 `+18` 的索引选输入指针，不是按 `capture_id` 搜索。另有失败路径压入空指针（`ea0a0–b4`），不能按成功日志序号重建 FIFO。

### 编号从何而来，哪些通知已有副作用

`C+208/20c/5ac8/5ae0`（ExposureID、ContID、capture_id、SeqID）分别到 CP `80050775` 载荷 `+18/1c/1c8/1e0`，再到 MP ImageParam `+98/9c/7fc/814`。`205174…19c` 构造 `1006`：`+4` 序列、`+8=f000`、`+c` 拍摄号、`+10` 连拍号；曝光号在此只见于日志。CP `a6be50` 的 `1017` 带 `+4` 序列、`+8` 拍摄号。`a6bb32 → a63efa → a38b50` 从编号表取号；M `13250c` 初始化的 1024 项是编号，不是缓存容量，编号可能重置或被派生对象继承。核对须在原消息字段尚未被 AP 舍弃时完成；仅有 AP 队列摘要不够。

- `1000 → 2e2ec18 → 队列 6 → 2dbe568`：首张登记前已能设置序列状态、拍摄组 `S+4a0`，有条件另建回看组 `S+4f0`。其中 `2dbe7b0…2dbe7d8` 对应 `df capture_encoding`，`2dbe7ec → 2db4430` 对应 `114 db_resitration_state`（原件拼写）。SDB 核对 getter `292eeb0 / 292f6f8` 和单元 `8229b70 / 8229ecc`，STBY 前后双读均 `(0,0)`。任一活动可否决原厂编号路径的留帧和提交，但零不能证明从未登记。`1002 → 2e2e984 → 队列 1 → 2db4794` 的这个消费者只控制访问灯，未转交逐帧编号。`1015` 才到取消队列 3。
- `1017` 后，M `ea788 / ea794` 更新媒体累计和序号，`eaec0 → 28d5fc` 可发放内容号，`eb254` 可更新 SIDB。Capture 失败也未见对称撤销 AP 登记数。**在 `1006` 才决定丢弃过晚。**
- `1007` 的同一数量还由 `2dc2f44` 用于回看组的目标数，条件为 `current_contents_id == N-1`。延迟、重复或丢弃封组通知都可能影响后续组，不能据此结算独立文件。

## 2. 一个媒体内容键怎样覆盖两个文件

- M `eaca0–ead5c, eae64–ec0, eb048–060, eb11c–1ac, eb244–25c, eb308–350`：外层媒体索引 `s=0..3`，内层最多两个文件槽 `f=0..1`。`D = R+1a4+588*f`，`u32 D+0` 为类型，`u32 D+18 == ffffffff` 跳过；`D+48+106*s` 是该媒体路径，首字节零跳过。类型 `1`、`2` 的路径分别写入**同一** `sidb::recordInfo` 的 `+c1`、`+1c8`，`+4` 为 `R[+120+4*s]` 的 unique ID。`CreateFilePathInternal` 的分支表 `M 2cbcd0` 与 `e2c44–64, e2c78–94, e2cfc–e2d14` 对应 `1=JPG, 2=ARW`。两种路径都存在时仍按该媒体发一次 ID、更新一次内容记录，不是每个后缀一个 ID。
- Capture 与 RecordStill 的原生输出均为 `u32 +4=count; +8+8*i={u32 media_id,u32 unique_id}`。后者在 M `e98f4–e9950, e99ec–e9a08` 对两个文件槽做 **或** 判断，合格媒体仅追加一次，media 来自 `g_msidconv+7c+80*s`，unique 来自 `R+120+4*s`。A `2e5f3e4–460, 2e791ec–22c, 2e79430–438` 转成 `+0=转换后返回码, +4=count, +8+4*i=media, +18+4*i=unique`。`i` 是紧凑输出序号，不一定等于 `s`。
- A `2dc2894–2dc28f0, 2dc2938–2988, 2dc2a58–2dc2ad8, 2e78f8c–2e78fc0`：still info 两组步长 `35c`，AP 格式值 **0** 取组内 `+c` 的 JPG 信息，**2** 取 `+ec` 的 RAW 信息。wrapper 按格式重排为 RecordStill 输入的 JPG 指针数组 `+8/+10`、RAW `+18/+20`。M `e6a50–acc` 分别复制 `e0`、`170` 字节的描述结构，不是原片字节。不要把 AP 格式值当 M 的类型值。

## 3. 写入屏障、两次通知和真正的回执表

1. **文件层。** M `efe24–eff38` 为每个媒体收集有效的 `D`，每项 `20` 字节，把 `D+20+s` 的字节覆盖到副本 `+1c`，并以 `eff20` 最后一次赋值记录该媒体最后一个有效 `f`。`f0134–154, f04e4–54c, f0580–5a8, f075c–764` 在普通写路径按当前 `f` 提交 `Fsys_WriteDirectFileAsyncV2`，回调上下文 `+1670=R, +1678=f, +15e0=s, +15e4=是否最后槽`。**最后槽按枚举顺序选，不是最后返回的回调。** `f01d4–230` 另有 pseudo 分支，不等于真实写入。
2. **计数与错误。** M `f0290–29c → ef2f8` 登记 `(R,f)` 的请求数；`e654c–e65e0` 把上下文和回调结果排入 `_write_finished`。`efa14–2c` 将非零结果存入按 `s` 索引的 `37efe8+4*s`；`efa74–90, efb98–bb0, efc30–58` 仅最后槽汇入错误、登记 `100d` countdown 和 DB 任务、清该媒体错误，各槽均通知完成计数（`ef4e4–4f0`）。`ee0f0–1cc` 对有效且有请求记录的槽比较 `g_fsysWriteFinishedCount[R][f]` 和 `g_fsysWriteRequestCount[R][f]`，不等则不放行；队首检查 `ee774–794` 后才走 `ee298` 发 countdown、`ee308` 投递 DB 工作。**计数相等不是逐文件结果全零**；未证回调顺序及汇总码覆盖所有迟到错误。同步提交非零另走 `f05e4–f06fc`，不能假设必有正常回调。
3. **内容层。** M `_write_db` 在 `de7ec–850` 构造 `100c`，之后 `de868` 才 `sidb::NotifyChangeEvent`。`de60c/de628` 可直接跳到事件构造，`de6ec` 也可绕过 `de6fc` 的 `sidb::Flush`。另一个明确反例：`_record_still` 的错误清理 `e6cc8–e6d8c → e7d14–5c` 清空事件、调用 `sidb::Delete`，仍可发 `100c`，结果 `2`，键未回填。不能按事件名判断成功。

M `b69ec–b6a04` 接收 Init 的 `+80/+88` 两个回调，`b4700–b4750` 分别派发。A `2e5bb88, 2e5bc54–5c, 2e5be04–0c, 2e5bef8` 对应 `2e70eb8` 和 `2e6fcb4`。下表仅限事件 `+4 == 1` 的普通分支（A `2e7932c–350` 设输入 `+4=1`，非通用模式）。

| `100c` 原事件（长 `58`） | A `2e70eec–2e70f6c` 生成的 `14` 字节 payload |
|---|---|
| `+8 / +c` | `+0 / +4`：media / unique |
| `+10`；`+14`、`+34` 两个 `20` 字节描述 | `+8` 数目；按数目只摘 `+30/+50 → +c/+d` 两个字节，**不保留描述首字的类型**。字节在写前已装配，不是两次写成功位。 |
| `+54` | `+10`：经 `2e53a14` 转换的汇总结果。`2e70f78–98` 另在原码零时发 `112`，只附 media。 |

**可复核的 join：** A `2dc29d8–2dc2a54, 2dc2b04–0c` 在 RecordStill 返回零时向 `S+550` 追加 `34` 字节记录：`u32 n; item[4]`，每项 `c` 字节，`+0 media, +4 unique, +8 seen=0, +9 flag=0`。这里没有 `capture_id`。队列 `a` 的 `2dc1d88` 在 `2dc1eb8–1f20` 逐项比较两个 ID，双等才设 `seen=1`；任一摘要字节非零则置 `flag=1`。`2dc1f24–88` 在命中且该记录所有项已见时调用 `2dc0514` 并移除；`2dc057c–594 → 2ddbfe4 → 2e61644–650` 将每一对 ID 实际传给 `sidb::Select(media,unique,&record,1)`。**seen 不是 success**：该匹配循环不以 `payload+10==0` 为条件；查数据库也不是取得不可变文件句柄。

## 4. 哪些“批次结束”和“取消”存在

- **连拍计数封组**：正常分支 A `2dbe8c4–e0` 给 `S+4a0` 加入 `18` 字节项，`+8` 已到数初值 0，`+10` 目标初值全 1。`2dbd598–5b0` 每次 cap entry 在 Capture 之前自增。imaging `1007`（`2e2cf4c–54 → 2e2e9f4–ea30`）把原 `u32 +c` 零扩展；队列 `2 → 2dc396c → 2dc2d68` 的 `cont_count_proc_normal` 在 `2dc2df8–2e18` 填入目标并比较。数先到或 entry 先到均有相等检查（`2dbd668–6fc, 2dc2e10–ea8`）；通常相等调用 `GroupingEnd` 并出队，首字 `3` 的分支在 entry 侧提前调用。M `deca8–ded00` 对置位媒体排 `_write_db_from_grouping_end` 后清标志，`de9a4` 有 Flush。它结算的是分组，不等待上面的 `seen` 表。
- **全局写忙清空**：A `2db9f94–2dba104` 对照 `S+e28/e98/f08` 的媒体 ID 累加 `S+540/544/548`。`100d` 的 wrapper `2e6fce8–fd3c` 只传 media 和结果，丢弃 unique；队列 `18` 的 `2db9df8 → 2db9cd8` 减前两路。`100c` 的 `2dc1e48–54 → 2dba5cc` 处理前两路状态、减第三路，`2dba7b4–b8, 2dbaa18–54` 检查三路归零后可发 `MODEL_ALL_STILL_WRITE_FINISHED`（`3002f`）。这发生在双 ID 匹配之前。RecordStill 失败也可用 `S+ca0` 另存的返回码、数量和媒体列表（`2db5190–52c4`），在 `2dc2c78–cc8` 调同一套计数处理。**无批号、无逐件成功保证。**
- **取消**：队列 `3 → 2dbe068` 的 `capture_cancel_proc` 更新模型状态；`2dbe1d8–244` 普通条件下直接返回，特殊状态转间隔、像素位移或焦点包围失败处理，部分也调用 GroupingEnd（`2dbc2b8, 2dbdf68`）。未见按 `capture_id` 或 `(media,unique)` 撤销已提交双文件、回滚已写项或丢弃任意预拍批次的接口。不能把错误清理、dummy flush 或取消拍摄当成这种保证。

## 交接判据

离线记录若保留了同一次 `still_info` 的 `+748`、该次 RecordStill 的返回列表及原 `100c`，可先按**同一调用**建立 `capture_id → {(media,unique)}` 旁证，再按双键核对通知；只有压缩后的 AP payload 时不能恢复文件类型。还缺同轮证据把这个编号对应到 S2 前的真实曝光，并将同键 JPG、ARW 各自的路径、成功结果与最终可读原件闭合。未知、缺件、错误或重复均不计成功；不据此生成 `FxRawReceipt` 或触发 [SSD 副本](still-storage-audit.md)。

## 统一符号库复核第三路写入（PRETRACE v2）

`model_settings` 与原件描述表均给出两个 4 字节单元。`direct_calls` 的四个 BL 目标与原件一致。调用处另核对 ID、操作数及增减方向：

| 原厂名 / ID | 单元 VA / getter | 原厂记录流程 |
|---|---|---|
| `num_of_writing_buffer_images_pseudo` / `727` | `8322434` / `293c87c` | `2dba0fc–134` 给 `S+548` 加一后发布；`2dba664–6b8` 比较媒体 ID 后减一并发布。调用点 `2dba108`、`2dba68c`。 |
| `media_still_writing_state_pseudo` / `6ef` | `83220bc` / `293bfbc` | `2dba14c–178` 传 1；`2dba6cc–700` 在 `S+548` 为零时传 0。调用点 `2dba14c`、`2dba6d8`。 |

这不是物理第三卡槽，不等于预拍环形缓冲。新检查只在忙或未知时否决空闲；两值为零不证明文件成功。`extern_stlrec_capture_count` (`109e`) 在 `2aaaad4` 和 `2ae6fa0` 等处涉及外部数据块 `+83c` 拷贝，未证明每帧更新，不作曝光计数。`current_unique_id0` 仍未证实能关联指定的 S2 前曝光，不作为写入回执。
