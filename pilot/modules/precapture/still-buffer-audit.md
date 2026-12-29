# Pilot · ILME-FX30 6.01 — still-buffer audit

**Decision: keep “No source”.** Neither route has a verified FX30 producer. A real pre-capture needs a distinct main still **exposed before full press (S2)** and identifiable in the result. Encoding can finish later for a native queue; the current JPEG consumer must receive the complete image **before it freezes at S2**.

Read-only review, 2026-12-29. Local paths are relative to this directory; `U` = `../../upstream/` ([Pilot](https://github.com/Himpq/Pilot), Himpq and contributors, `827b900`); FX30 target: `U/models.json:55–74`. [Existing FX30 observations](../../docs/monitor-precapture.md#L3-L9) establish photo-state changes and an ordinary single shot, not retained frames. No device testing in this audit.

[FX30 6.01 原厂 CP 静态核对](still-cp-static.md)：S1/S2 分流、曝光编号、RAW 申请队列与共享句柄的归还边界。

## Feasibility matrix

| Route | Evidence and limit | Next check using existing evidence only |
|---|---|---|
| **Native capture queue → normal still processing** | **Unverified; investigate first.** [Sony’s FX30 Drive Mode list](https://helpguide.sony.net/ilc/2220/v1/en/contents/TP1000867609.html) lists single, timer and brackets, not Hi/Hi+. This is a menu reference, not a 6.01 pipeline trace. `../burst/pilot_burst.c:1` concerns menu visibility; `../../sd.md:65–76` distinguishes settings from actual shooting. Neither proves a running burst or half-press retention. | The [6.01 profile](still-input.md) confirmed single → Hi+ with compressed RAW+JPEG unchanged. The owner reported about 11-13 shots in a burst; this does not establish any pre-S2 exposure. Look for distinct capture IDs entering a camera-owned queue during half-press (S1), release-only drain, and those same pre-S2 IDs in normal output after S2. Pool activity alone cannot prove this. No early JPEG required. |
| **Already-encoded main JPEG → Pilot ring** | **Consumer verified on host only.** `precapture.h:58–69`, `pilot_precapture.c:248–263,430–464`: copies 1–32 spans per baseline JPEG while armed. `../tests/test_photo.c:127–142` rejects delivery at 36 after freeze at 35 even for capture at 34. `../tests/test_photo_interop.py` now uses three different generated images, not sensor exposures. A fourth sample timestamped exactly at S2 is excluded. | Only pursue if an existing FX30 source supplies complete, independently decodable main JPEGs before freeze. Verify selected dimensions, source identity, valid lifetime through copy and capture/delivery times on one clock. `main_jpeg.h:5–8` checks structure, not provenance. |
| **StillHub, previews or playback** | **Not that feed.** `U/modules/comp_photo/README.md:3,19` and `U/sdk/pilot_general_hook.h:9–13,61–63,71–83` describe α6700 **pre-encode** MainYc and separate screen/thumbnail planes. `U/modules/pilot_share/share_trigger.h:84–105` resolves an existing playback item. | Exclude these as evidence of pre-S2 JPEG delivery. A preview or post-S2 photo cannot establish an earlier still exposure. |

## Why the community example favors the queue hypothesis

[α6700 v5.9.0][manual] is a **model-specific controller**, not evidence that stock S1 automatically produces JPEGs. `U/community.json:27–43` lists only ILCE-6700 2.00, ABI 2, CP UIPC v4, prerelease. FX30’s own UIPC target (`U/targets/fx30/patch.json:102–106`) does not establish equivalent capture behavior.

- **Design:** [electronic Hi/Hi+ only][drive]. S1 or AF-ON starts retention; release discards, S2 requests retained frames plus the ensuing burst. The [controller][ctrl] distinguishes the CP timeshift queue and RAW pool from [AP batch settlement][batch]. [Capacity][cap] depends on format, pool units per frame, reserve and rate—not a count of JPEG files. These are not FX30 parameters.
- **Observed:** the [release report][report] attributes buffering, drain and playback to **v5.8.43 on α6700**. That run lacked a full-press save; final v5.9.0 hardware retest was pending.

**Stop rule:** compare only existing, time-aligned FX30 6.01 records for idle, S1-only cancellation and S1→S2. If exposure ordering or frame-to-output identity is ambiguous, leave both routes unverified. Do not infer support from counters, filenames or timestamps assigned on delivery.

[drive]: https://github.com/zhuorantiancheng/a6700-precapture/blob/e90bf2d9805e4020ba124bc569d8d75fe571142c/docs/manual/en.md#L3-L7
[manual]: https://github.com/zhuorantiancheng/a6700-precapture/blob/e90bf2d9805e4020ba124bc569d8d75fe571142c/docs/manual/en.md#L48-L64
[ctrl]: https://github.com/zhuorantiancheng/a6700-precapture/blob/e90bf2d9805e4020ba124bc569d8d75fe571142c/controller/pilot_precapture_ctrl.c#L2637-L2668
[batch]: https://github.com/zhuorantiancheng/a6700-precapture/blob/e90bf2d9805e4020ba124bc569d8d75fe571142c/controller/pilot_precapture_ctrl.c#L3382-L3392
[cap]: https://github.com/zhuorantiancheng/a6700-precapture/blob/e90bf2d9805e4020ba124bc569d8d75fe571142c/controller/pilot_precapture_capacity.inc#L17-L86
[report]: https://github.com/zhuorantiancheng/a6700-precapture/blob/e90bf2d9805e4020ba124bc569d8d75fe571142c/docs/v5.9.0/REPORT.md#L3-L7


## 2026-12-29 · FX30 6.01 原厂写卡链路复核

只读本地 `menu-root/usr/lib/libmpr.so`（SHA-256 `2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce`），`nm -D -C` 核对签名、`aarch64-linux-gnu-objdump -dC` 核对调用者。下列为静态分支存在性，不表示每次调用顺序、特定分支一定执行或 ABI 可直接使用。

- `mpr::Capture` 可调用 `CreateFilePathInternal`、`DecideWriteFileFormat`、`sidb::IssueUniqueId`、`sidb::IssueGroupId` 和 `sidb::Update`。这些是媒体/数据库业务，不是已确认的传感器曝光接口。**不要用它来模拟半按**。
- `mpr::RecordStill → stillrecord::_record_still → _cache` 的参数含 `JpgInfo / RawInfo / HifInfo`。`stillrecord::FinalizeStillHeader` 内可见 `SetEvtStillTransferDataBuiltParam`、`AddStillCache`、`ReleaseStillCache`。本样本直接调用后两者的路径在文件头收尾阶段，不能仅凭 `Cache` 名称把它们接为半按的 RAW 保留和释放。
- `stillrecord::_write_finished → SetWriteDbParam / SetFsysWriteFinished` 与 `FinalizeStillHeader` 构造传输事件不是同一处。`STILL_TRANSFER_DATA_BUILT` 不能用作文件持久化证明；`STILL_WRITE_FINISHED` 的逐文件粒度也未确认。
- 本地 [appFw 字符串](../../../reference/fx30_fw/notes/appFw_strings.txt#L31902) 出现 `capture_id`、`recorded_media_id_list`、`recorded_unique_id_list`、`media_id / unique_id` 和 RAW/JPEG 各自的 `handle / size`。尚未证实请求、逐曝光、媒体内容、组及文件的对应关系。当前本地观测记录没有提供含共同标识的完整事件链。**不要把 `IssueGroupId` 直接当成 `FxRawReceipt.group`，也不要按相邻日志顺序配对。**

下一步需要的是同一轮真实曝光与缓存引用的对应记录，以及原厂所有权转移结果和双文件写入完成记录。只有累计分配、释放或待写数字不能为 `BEGIN/HOLD/DROP/SUBMIT/ABORT/IDLE` 提供有效实现。没有调用原厂函数或修改相机。
