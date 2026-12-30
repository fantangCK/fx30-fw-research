# PRETRACE v3 本地开发记录

本地 v3 仅是诊断构建，未上传 FX30。它不触发曝光、不保留 RAW、不改变 AP/CP 设置。

## 相对 v2 的变化

- `movie_input` 输出可审计证据：`REC` 行包含失败原因（`LEAF/CODE/CELL/TORN/RANGE/HAITA/MEDIA`）和两次完整四元组；恢复到待机时记录 `IDLE`。判定仍然是双读一致 + 两卡与原生状态一致，没有放宽安全互锁。
- `UNSYNC` 改成仅在值变化或按键边沿记录，字段为 `raw_alloc raw_free pending1 pending2 writing1 writing2 encode db`，避免 32 KiB 缓冲被重复行挤满。
- `DRAIN` 记录最后一次完整静默窗口的 ledger：`us idle_since capacity alloc cp mp`，只在按键释放、伪媒体队列空、账本空闲、录像状态双读为 STANDBY 且持续 600 ms 后生成。
- 固定缓冲为 `CP B/Q`、按键、释放和 footer 预留空间；`dropped` 仍然使会话不被标记为完整。
- 离线解析器和 host fixture 已支持 v3，并保留 v1/v2 兼容。

## 本地验证

- `wsl -d Ubuntu -u root -- bash pilot/local/modules/precapture/research/test_wtx.sh photo movie_input`
- `PYTHONPATH=pilot/tools python -B -m unittest pilot/tools/tests/test_photo_card_trace.py`
- AArch64 诊断产物：`pilot/local/modules/precapture/tests/v3/card/pilot_precapture.so`
- SHA-256：`13bee7fc3a1108ec7d9d038e482eda9889408b8be96f81f24f1c2edd9f4b440b`

`replay_card_v2.py` 依赖本机 Unicorn；当前 WSL 没有安装 Unicorn，因此没有把模拟回放结果冒充为通过。v3 已完成交叉编译、ELF/GLIBC 约束检查、C fixture 和 Python 解析器测试；真机仍需单独部署后才可确认 REC 原始四元组与 DRAIN 记录。
