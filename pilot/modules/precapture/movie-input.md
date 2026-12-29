# FX30 6.01：录像状态与编码流取证（2026-12-29）

**结论：已有可只读采样的 AP 录像状态，尚无经验证的编码包提供方。** 仅离线静态分析和 host 测试。没有实机时序证据，不能承诺 REC 边沿延迟、录制成功、写卡完成或视频源可用。不要用此结果单独开启预录或 USB 外录。

## 接线边界

`#include "movie_input.h"`，主程序在 AP 就绪、确认机型/版本和 appFw 加载基址后，按需调用 `FxMovieInput raw; FxMovieRec rec = fx_movie_input_read(api, appfw_base, &raw);`。头文件内联，无注册、线程、写操作、CP 或库函数探测。`raw` 可为 NULL。只用 SDK `memory_read`；`pilot/upstream/patch/pilot_memory.c` 按可读 PT_LOAD 的 `p_memsz` 检查范围，包含 BSS。每次校验四个 20 字节地址返回函数，再对四个 u32 读两轮。指令指纹不是整文件校验。双读不是原子快照。

- `FX_MOVIE_STANDBY`：`state/haita/slot1/slot2 = 0/0/1/1`。只表示未录，不能证明处在视频模式或编码器正在工作。
- `FX_MOVIE_RECORDING`：`1/1/0/1`、`1/1/1/0` 或 `1/1/0/0`。仅针对至少一张卡参与的 AP 录像共识，不涵盖纯 HDMI、仅网络或无卡外录。
- `FX_MOVIE_UNKNOWN`：无权限、版本指纹不符、读失败、双读变化、无效枚举或状态冲突。前四类 `raw` 全为 `UINT32_MAX`，稳定但冲突时保留原始四值。未知不是待机。不得以枚举真假判断；未知时中止本轮，重新确认安全待机后再建会话。不要把 `STANDBY` 当作 `FX_REC_MOVIE`，不能据此置 `FX_REC_SOURCE_OK`、`STORAGE_OK`、`SAFE`。仅在实机核对后考虑从 RECORDING 派生 `FX_REC_ACTIVE`。

## 状态证据

WSL `/root/fx30/fx30-qemu/runtime/analysis`，`ui-originals/appFw.so` SHA-256 `72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883`。以下是 ELF 虚拟偏移，非裸文件偏移。对照 `.rela.dyn` 的 RELATIVE 加数；模型描述符 +0x18 是相对 `0x8220540` 的偏移，+0x20 是大小 4。枚举描述符 +0x18 为数量，+0x20 指向 `{u32 值, u32 长度, 名称指针}` 数组。

|模型 ID|模型描述符|枚举描述符 → 枚举表|地址函数 → AP u32|值|
|---|---|---|---|---|
|79d|4a58ca8|4b66758 → 419ee18|293dae8 → 8322c18|0 STANDBY / 1 RECORDING / 2 INVALID|
|79e|4a58cd0|4b66780 → 41aaee8|293db10 → 8322c28|HAITA 0 STANDBY / 1 RECORDING|
|dfa|4a5f2d8|4b682d8 → 41b60b8|2944114 → 8364da4|slot1 0 RECORDING / 1 NOT_RECORDING|
|dfb|4a5f300|4b68300 → 41b60d8|294413c → 8364db4|slot2 同上|

`0x16a7024/48` 引用 `movie_recording_state_t`、`movie_recording_state_haita_t`；`0x284445c/4498` 的调用与紧随的 `0x79d/79e` 一致；`0x17a8088`、`0x1789590` 取值后与 1 比较。`0x2844270/78` 取两槽，`0x2a50a44` 在另两参数均非 1 时按任一槽为 0 判断；这里保守地只接受槽与两项 AP 状态一致，不声称复现全部原厂分支。`pilot/upstream/sdk/pilot_appfw_state.h` 及 `pilot_target_a6700_fw200.h` 的地址和 HAITA 待机 2 不可移植。`reference/fx30_fw/notes/appFw_strings.txt` 中的 `GetMovieRecStatus` 仅是导入；`reference/fx30-open-gate-test/PORT_NOTES.md` 的媒体速率结论和 `libmpr.so` 的 `GetMovieRecStatusInternal`（0xf3f7c，复制 0x88 字节）均不足以定位正在录像位。

## 编码源：可定位消费者，未证明能旁路

以下库在 `menu-root/usr/lib`。未加载或调用镜像代码。

- `menu-root/system/av-cam.bin`（SHA-256 `35a17d2db0131a1c2a83f29a11722b69924ea70eae801ff69d343cecddded8a3`）有 `sfmc_enc_state_cacherec.cpp`、`CACHE_REC_CACHING`、`cacheRecBackTime`、`augi_caching_queue` 及 `CdSeqCtrlEncProxyIf` 的分配/运行/释放日志。存在缓存状态机和代理编码路径，但不证明该机型待机已启用。尤其 `libmpr.so` 的 `MprIf::SetCacheRecParam` **0x2c5e30 只有 `mov w0,#0; ret`**，不能据返回值宣称可用。
- `libmpr.so`（SHA-256 `2ba4e927c2f9eef19802c46adbce8de3902536af300a9827b22356658924e9ce`）：正式录像优先追 `0x11e01c/11e5b0` 调用 `Codec::GetVideoInfoReadList/GetAudioInfoReadList`，`0x11ebb4/11ec1c` 调 `XavcsMovieWriter::MakeVideoEsList/MakeAudioEsList`，后两者在 `0x11aa08/11ab30` 调 `GetEncESBufferAreaInfo`。为 C++ 对象、向量及 `StreamType` 上下文，非已验证订阅 API。`GetVideoEsWriteList` 在 `0x2852bc` 调 `UpdateVideoEsReadPointer`，不能按函数名推定无副作用。尚未证明主流/代理区分、包所有权、存活期、时间基或随机访问点。
- `libInfraRtmpLiveStreaming.so` 与 `libInfraSrtLiveStreaming.so` 导入 `eslib_get_handle/set_esread_property/start/stop`；`libInfraVericLiveStreaming.so` 另导入 `eslib_set_callback_func`、`eslib_cmn_src_update_readindex`。`libEsCodecLibrary.so` 中 `0x2a18/2ba4` 调视频/音频 readdata，`0x3998/3a24`、`0x387c/3908` 推进读索引。`gstplugin/libPluginRtmpLiveStream.so` 同样有 ES 源、映射和读索引函数。不能抢占原厂消费者，也没有证据表明回调可追加或普通待机存在这些流。
- `libInfraStreamingUsb.so` 的 `InfraStreamingUsbVideoEsMgr::rcvEvtStreamOn/Off`、`anaVdtMsgAsync` 属 UVC 会话，不是 USB 存储录像输入。`libObj.so` 动态导出未找到相应电影 ES 订阅，图形复制不能代替编码流。

## 最小下一步

1. 经授权的后续真机验收先只记录单调时间、四个原值及判定；普通视频单卡两槽分别测待机 → REC → 停录 → 待机，另测双卡、拒录、纯 HDMI、切模式。对齐原厂 REC 指示和实际文件，确认首尾未知窗口。休眠、WBI、冷启动后重取基址与基线，不沿用上一轮。
2. 离线优先还原 `0x11ebb4` 前后的 `StreamType`、VideoInfo 与 ES 分片长度/回绕、DTS/PTS 及释放点；先证明已存在且可非消费复制的主流/代理包，再接独立预录消费者。原厂卡槽外录不依赖取流。预录另须证明 **按 REC 前** 连续产出、可独立解码且时间轴连续；只在 REC 后有包不合格。未证明之前不注册回调、不启动推流、不动读指针。

Host 在独立 `/tmp` 以 `cc -std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30 -Ipilot/upstream/patch pilot/modules/tests/test_movie_input.c -o /tmp/.../test` 编译。无参数走 fixture；可传原版 `appFw.so` 路径实读四段 `.text`，BSS 仍由 fixture 提供。两组、ASan/UBSan 和 AArch64 对象编译通过；不等于实机动态验证。
