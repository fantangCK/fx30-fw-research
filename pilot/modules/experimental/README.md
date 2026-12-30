# FX30 Pilot 实验工具：电脑监看和外录

这些工具在电脑上运行，不进入相机菜单或 SD 包，不写固件。FX30 6.01 的 USB 实机、机内帧源、快门、面板和闪光控制接口尚未验证。外录指电脑保存系统可见的视频流，不是机身写 USB SSD。

## 使用（仓库根目录，Windows）

需要 Python、Tk、Pillow、NumPy，以及 PATH 中带 DirectShow、libx264 的 FFmpeg。先用本地视频试用。最后一个参数改为可选的英文小写主题名（默认 `usb_capture`），不再接受任意目录。工具会打印实际结果目录 `pilot/local/modules/precapture/results/<topic>/run_001/`，再次运行自动递增。照片批次在 `photos/run_001/`，临时分段在 `temp/tests/precapture/usb_capture/`，失败时保留到本轮的 `recovery/`。

```powershell
python pilot/tools/usb_capture.py --file sample.mp4 replay
ffmpeg -hide_banner -list_devices true -f dshow -i dummy
python pilot/tools/usb_capture.py --device "视频设备名" --audio "音频设备名" --seconds 3
```

设备名照列表填写；列表命令列完退出报错属正常。无音频时省略 `--audio`，不会自动选电脑麦克风。没有可见视频设备时不能直接外录。`--record` 从启动开始保存；`--headless --record` 不显示界面。

- 波形、伪色、OG 构图线：使用有效画面，`--primary 16:9 --secondary 9:16`，单框可选 `off`。8 位全范围 RGB 近似亮度，不是 Log/IRE 测量。叠加不写入录制帧。
- 照片预拍：点 Half press 开始缓存，Save photos 一次性保存最近窗口的 PNG，Cancel photos 取消。预览宽 768，最多 8 帧/秒、64 MiB，30 秒解除待机；不是全分辨率照片或 RAW。开始录像会取消照片缓存。
- 视频预录：启动即向新目录写临时 TS，按约 1 秒关键帧分段；`--seconds 1..10` 保留最近若干整段和当前段，按预览帧检查 256 MiB 预算。Record + preroll 保留缓存并继续录；Stop and exit 停止并封装 `recording.mkv`，未点录像则丢弃视频缓存。视频按输入尺寸转 H.264 8-bit 4:2:0，有音频时转 AAC，不是源文件直拷。留足两份文件空间；异常先保留分段，检查后手工清理。断线、休眠前先停止，恢复后新建会话，不自动续录。
- 温度：`--log 本地追加日志路径` 仅显示启动后新增的 checks 温度记录，接收后 10 秒过期；CP 候选值单独标注。需自行同步日志并触发读数，不调风扇。
- LCD：用 `python pilot/tools/monitor_preview.py --calibrate measurements.csv <新的校准输出目录>` 生成预览 LUT。将生成的 JSON 路径传给 `usb_capture.py --lut`，仅改变构图窗，不改变波形、伪色或保存文件。不要把输出散放在 `pilot/local` 根目录。
- 外接闪光：`python pilot/tools/monitor_preview.py --exif photo.jpg` 读取机型、软件字段和 EXIF Flash 标志。只报告标签，不能证明物理触发、外闪类型、TTL、预闪或整幅同步。见[外部证据](external_flash/README.md)。

## 验证

`python -m unittest discover -s pilot/tools -p "test_*.py" -v`，音视频回归需要 ffmpeg 和 ffprobe。WSL 在本目录运行 `cc -std=c11 -Wall -Wextra -Werror test_features.c features.c -o /tmp/fx30-exp-test && /tmp/fx30-exp-test`，检查 C 波形、构图和闪光参考数据。`contracts.h` 只保留将来机内接入的结构声明。
