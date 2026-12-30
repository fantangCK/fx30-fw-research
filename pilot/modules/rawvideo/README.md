# RAW Video (LAB) · FX30 6.01

`pilot_rawvideo.so` 是独立的 12-bit Bayer → DNG 序列写入端，**还不能用机身 REC 键内录**。借鉴 [A7 IV 方法 23](../../../reference/sony-a7m4-custom-firmware/methods/23-internal-raw-video-cinemadng-sraw/README.md) 中帧源与写入分离的设计，未移植 A7 IV 地址、传感器参数、CP patch 或机型专用色彩矩阵。没有 RDC6/SRAW、音频、时间码、陀螺仪或 USB 控制；未验证 Resolve 导入、机身文件系统和持续帧率。

## 为什么独立

- `videomodel` 控制原厂视频模式与编码设置，`playback` 处理回放。这里只通过 `dlsym` 调用 `pilot_videomodel_mode()`，缺失、过渡、故障、OG、HD 超采等非零返回值都阻止写入。查询不是排他锁；不接管原厂录像、不主动切回 Standard。
- `raw` 管照片 RAW/ADC14，`precapture` 缓存编码照片和 GOP，`monitor` 的 44×30 OPD 为测光而非像素，均不能充当视频 Bayer 源。这个模块不访问 AP/CP 固件内存，不注册后台任务，不写 PDT，不在唤醒时自动恢复录制。
- 设备端还需要验证帧的来源、所有权、有效位、Bayer 相位与色彩参数、跨处理器传输、视频模式和录制排他条件、存储挂载与写盘协议。机身卡不保证可用 POSIX 路径访问。**不要将未知缓冲或原厂活动媒体直接传入。**

## 接口与边界

见 [rawvideo.h](rawvideo.h)。相机端通过 Pilot 加载，菜单只提供 `RAW Video (LAB)` 状态查询。默认 `No source`，不伪造录制开关。使用原生模块列表或分组视图的「Pilot 设置 → 模块管理」；未修改视频设置页或七行导航。

1. 在独立、串行的 I/O 线程调用 `pilot_rawvideo_begin_v1`。上层必须独占一个已验证的私有目录和整个采集会话，保证模式、帧源、可写介质和排他条件，提供真实的 D65 XYZ→camera 矩阵（分母 10000）、白平衡中性点、黑白电平、帧率及 CFA。按编号独占新建 `C0000001` 等目录，返回非零会话号；旧目录不会续写。失败可能留下空目录。
2. 每帧重新核实四个条件，调用 `pilot_rawvideo_frame_v1`；右对齐 12 位、`uint16_t` 容器、`stride` 按采样数计，完整帧保持只读直至返回。输入序号连续、采集时间严格递增。输出 `F0000001.DNG` 起，单条带、MSB 优先，帧率写入 `FrameRate`，不把采集时间伪装成 SMPTE 时间码。按 48 KiB 分块打包，每帧同步文件和目录，优先正确性而非吞吐。
3. 每个调用必须检查返回值。旧会话不影响新会话。有效会话收到坏帧、丢帧或写入失败会停止，保留此前已完成帧，尽力删除本次未完成文件。禁止并发、重入；忙时返回 0，不表示已完成关闭。停录、失去源、存储变化、切模式、休眠或卸载前停止投帧并串行调用 `pilot_rawvideo_end_v1`；正常结束需至少一帧。断电或底层清理失败时可能留有残帧，禁止自动续写。

## 构建和验证

在 WSL ext4 的 `pilot/` 副本，沿用工程的 `PILOT_A6700_SYSROOT` 和冻结 `PILOT_SDK`。单独编译：`bash modules/rawvideo/build.sh`。完整实验包示例：

```bash
out=$(mktemp -d)
PILOT_RAWVIDEO_LAB=1 PILOT_SD_OUT="$out" bash modules/build-sync.sh
```

默认不开启，单独启用时标准包从 10 增到 11 个模块。加载器上限 16 个，不能直接叠加到已经满员的配置。不要将实验包覆盖在用卡。

主机测试：[test_rawvideo.c](../tests/test_rawvideo.c)，已加入 `modules/tests/run.sh`。从 Windows 仓库根可执行 `python -B pilot/local/tools/tests/test.py host`。导航回归使用仓库 `upstream` 对应的测试和菜单源码，不能用打包专用的冻结 SDK 替代。测试使用合成数据和模拟视频状态，不是真机验收。单测程序可接收一个空目录参数保留输出供检查，含故意制造的碰撞文件；只使用 `C0000001` 的两帧做解码对照。
