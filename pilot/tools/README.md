# Pilot 主机工具

以下命令从仓库根目录运行。按数据来源选入口：只分析本地文件用第一组；读取相机状态用第二组。框架安装、恢复不在这里，仍走 [Pilot 部署说明](../README.md)。

## 离线文件与电脑监看

| 任务 | 入口 | 输入或输出 |
|---|---|---|
| 波形、伪色、构图 | [monitor_preview.py](monitor_preview.py) `IMAGE NEW.png` | 输入为无黑边有效画面；输出不覆盖已有文件 |
| 闪光 EXIF | `monitor_preview.py --exif IMAGE` | 只打印标签，不证明物理闪光 |
| LCD 预览校准 | `monitor_preview.py --calibrate CSV NEW_DIR [--preview IMAGE]` | CSV 表头 `code,R,G,B`；输出 LUT 和可选预览，不修改机身 |
| 电脑预录和照片缓存 | [usb_capture.py](usb_capture.py) | 本地视频或 DirectShow 视频流；[使用与依赖](../modules/experimental/README.md) |
| 非视频编辑与合成 | [nonvideo_editor.py](nonvideo_editor.py)、[nonvideo_photo.py](nonvideo_photo.py) | `nonvideo_sessions.py` 是内部状态机；[验证范围](../docs/nonvideo-matrix.md) |
| USB 时间线、卷快照比较 | [usb_host_timeline.py](usb_host_timeline.py)、[usb_fsys_volume.py](usb_fsys_volume.py) | 本地日志或[双快照 JSON](usb_fsys_volume.md)，不是写盘授权 |
| UPM 离线报告 | [upm.py](upm.py) `callers` / `jumps` / `logs` | 显式指定本地重定位表、模块或共享库，不依赖固定 WSL 路径 |
| 固件离线核对 | [fx30_preflight.py](fx30_preflight.py)、[opd_layout.py](opd_layout.py)、[og4_audit.py](og4_audit.py) | 分别核对 rootfs、OPD 布局、OG 资料 |
| 照片取证 | [photo_ap_static.py](photo_ap_static.py)、[photo_cp_static.py](photo_cp_static.py)、[photo_cp_replay.py](photo_cp_replay.py) | AP 表、CP 静态检查、局部指令回放分开；[证据边界](../modules/precapture/still-upstream-port.md) |

```sh
python pilot/tools/monitor_preview.py frame.png sheet.png --primary 16:9 --secondary 9:16
python pilot/tools/upm.py callers upm_reloc.txt
python pilot/tools/upm.py jumps upm.ko upm_reloc.txt
python pilot/tools/upm.py logs sample.so
```

## 相机只读观察与日志

- [sdb_read.py](sdb_read.py) 的 `rec`、`cp`、`thermal` 分别读取 AP 录像状态、CP 字和 Linux 温度节点。需要 `pilot/upstream` 的 SDB 客户端。只在本机环境中提供 `SDB_TOKEN`，不要写进命令、日志或 Git。`--help` 不连接相机。
- 专项观察：[cp_rec_probe.py](cp_rec_probe.py) 对照 REC 与 USB，[photo_read_sdb.py](photo_read_sdb.py) 读照片状态，[lcd_read_sdb.py](lcd_read_sdb.py) 读显示状态，[usb_role_probe.py](usb_role_probe.py) 读 USB 角色，[og_readback.py](og_readback.py) 拉取 OG 日志及读回。`usb_lan_trace.py` 是辅助库，不是命令行入口。
- [log_receiver.py](log_receiver.py) 接收日志；[log_viewer.py](log_viewer.py) 临时展示已挂载的 SD 日志。两者涉及网络服务，和离线分析分开使用。
- `menu_rows.py`、`menu_v3.py` 是构建步骤，只处理临时源码副本。`scan-og-sites.py`、`og-engine.py` 是 QEMU 实验件，后者可写模拟器内存，不属于只读探针。

## 旧脚本迁移

| 原脚本 | 现在使用 |
|---|---|
| `cp_read_sdb.py`、`rec_read_sdb.py`、`thermal_report.py` | `sdb_read.py cp`、`sdb_read.py rec`、`sdb_read.py thermal`，原参数接在子命令之后 |
| `_upm_callers.py`、`_upm_jmptable.py`、`_upm_logtable.py` | `upm.py callers RELOCS`、`upm.py jumps MODULE RELOCS`、`upm.py logs LIBRARY [START_HEX END_HEX]` |
| `monitor_inputs.py`、`lcd_calibration.py` | `monitor_preview.py --exif`、`monitor_preview.py --calibrate` |
| `capture_buffer.py` | 缓存与温度日志跟随 `usb_capture.py`；LUT 校验在 `monitor_preview.py` |

## 回归测试

测试放在 [tests/](tests/)，不需要相机或凭据。整套测试需要 NumPy、Pillow 和本地 C 编译器；媒体用例需要 FFmpeg 与 ffprobe，USB-LAN 采集模拟需要 POSIX `sh`。

```sh
python -B -m unittest discover -s pilot/tools -p "test_*.py"
python -B -m unittest pilot.tools.tests.test_cp_rec_probe
python -B -m unittest pilot.tools.tests.test_monitor_preview
```
