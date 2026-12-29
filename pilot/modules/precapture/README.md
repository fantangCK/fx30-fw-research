# FX30 预拍摄：电平提供方接线

现有菜单、构建参数和旧手动/事件 API 不变。以下是第三种互斥入口，不自动探测相机。上游 `comp_photo` 说明的是 α6700 的 JPEG 管线，`pilot_canvas` 的快门观察能力也未在本地证实适用于 FX30。不能把取景通知、RGB 预览、缩略图或全按之后才产生的照片作为预拍输入。

1. UI 线程在关闭状态绑定 `pilot_precapture_bind_v1` 或 `pilot_precapture_bind_dir_v1`（提供方私有目录，不是 DCIM），调用 `pilot_precapture_attach_levels_v1()`，检查非零 session；失败则由绑定方解绑。再由用户开启菜单。不要与 `attach_v1` 混用。
2. 提供方串行投递 `pilot_precapture_sample_v1(session, flags, now_us, &ticket)`：每次变化和定时轮询都报，写入期间也报。每次独立确认静态档 `STILL`、可写存储 `STORAGE_OK`、有实际完整编码照片源 `SOURCE_OK`、无录制/模式切换等冲突 `SAFE`，再按实况附加 `S1`、`S2`（均带 `FX_PRE_` 前缀）。不能无条件传 REQUIRED。任一条件未知就清对应位并立即上报。未知位、倒时、缺少互锁均停止本轮，已开始的单帧写入不可撤回。
3. 先观察双键松开 `IDLE`，再半按 `ARMED`。采集时保存 `(session,ticket,captured_us)`，不可在编码完成时补领票号。每张完整照片调用一次 `pilot_precapture_parts_v1(session,ticket,parts,n,captured_us,delivered_us)`；单块也可。1–32 段顺序拼接，返回前复制，不解析编码、不推断完整性。不要在实时回调里做大块复制。采集时间须严格递增，允许晚于轮询交付；超窗、重复、旧票、全按后到达的帧不入队。时间均为同源单调微秒，30 秒超时依赖提供方持续轮询。
4. S2 可伴随 S1 下降；`QUEUED` 只表示非空批次冻结。`WAIT_RELEASE` 时继续轮询，写完后须重新观察安全松开，不能按住连触发。`REJECTED` 不能当成已保存。用 `status_v1` 在下一次半按前读取 `writing/failed/cancelled/saved`。目录端按原始字节写入，失败不重试，目录同步失败可能留下未确认文件；核对文件而不是推断成功。
5. 断流、休眠、退出前立即 `event_v1(session,FX_PRE_ABORT,now_us)`，停交，等 writing 清零后 UI 线程 `detach_v1`，成功前不得卸载。恢复、WBI 或冷启后重新核对源、互锁和存储，再建立新会话；不自动重放。无硬件 watchdog。

Host 测试中的分段字节仅验证传输与文件读回，不是相机照片。尚需 FX30 真实 S1/S2、半按期间连续编码静态照片、存储和模式互锁的提供方以及实机验收。
