# RAMFX 6.01 整合测试版 · OG 回放与 Still 预启用

适用于 Sony ILME-FX30 6.01。当前默认包为 ramfx/real-camera-package-ogplay-still-601。此前真机有 5.7K 录制、4K OG 回放成功反馈，旧 AVDEC8K 包曾显示 On *。本版加入了新的回放分类和模式时序，尚无真机解码结论。

## 功能

RAW、连拍、Creative Looks（含 R/B 诊断）、OG Playback、Video Settings、Version 在同一模块中。录像设置保留 Recording Setup、4K OG、5.7K OG 25p、HD 超采、Quality、Status。4K OG 不显示帧率，关闭的 OG、OS 省略。5.7K 沿用 PAL、XAVC S 4K、25p 及原来的质量、Proxy 和 S&Q 检查。先在 Still 选择 OG，出现 OG ready 后切到 Movie；恢复 Stock 回 Still。首次切换生效需要真机验证。

## 回放测试

先备份卡内素材，使用已有样片副本。停止录制，退出回放、缩略图和写卡操作。USB 导入有服务分区临时写入；启用回放在 RAM 中改代码，可能卡死。只在机身菜单确认时尝试切换。

1. OG Playback → AVDEC8K: On (test)。星号只表示内存校验通过。
2. 先验证 AVDEC8K: Off。再开启 AVDEC8K，选择 OG geometry (test)。第三项额外更改 av-cam 的 pbformat 和 pbaspect。目标是让 3840×2560 与 5760×3840 进入格式 23、比例类 2。新分支保留普通 4K、DCI 和 8K 分类。
3. 先试普通 4K，再试 4K OG、5.7K OG。记录能否打开、首帧、音画、连续播放、退出与再进入。先前 libmpr 的两个 OG 配置分别通过各自尺寸的 PlaybackValidator。若某尺寸无法打开，记录当前 OG 配置、素材尺寸、编码及相机提示。新选项没有写 libmpr，也没有把 Unicorn 临时执行区移入真机。
4. 恢复顺序为退出播放 → AVDEC8K: On (test)（撤销 geometry）→ AVDEC8K: Off。不能从 geometry 直接关到 Off。出现 PB-E 错误先记录屏幕，停止继续改写。E10/E11 或卡死需冷启动，正常关机后断电再开，确认旧菜单消失。回滚无法覆盖硬件死锁、掉电或并发执行中的指令。

## 完整性和测试

- 主模块 121304 字节，SHA-256 c96418aced2f444fb779e57619609a85bb1728fc14a0ebf06603646cd8f75876。
- 触发库 11800 字节，SHA-256 29a2aba8205032c6c85b189c83710614ccb511b3bad0340cbe3df5bca210ad39。
- 分片 61440 + 59864 字节。重建与原包逐文件一致。最高 GLIBC 2.17。
- python fx30.py load-ramfx-chunked --dry-run 模拟加载 1 次，服务文件剩余 0。python ramfx/tools/test-full-package.py 核对实际分片、触发器、菜单和 62 个分类字。使用 requirements.txt 对应的 Python 环境。
- 以原厂 av.bin 在普通文件夹具中验证 10 个解码器故障和 124 个几何分支故障，均恢复到原状态。Unicorn 运行新 av-cam 指令对照 270 组尺寸。另一个 120 组测试含实验性 libmpr 分支，仅在离线实验区执行。
- QEMU 在 Still 时序更新前显示三项，首个代码页读到 0x00 而非 0x08，PB-E04 @115000 保护生效，未执行写入。后续按要求停用 QEMU。设备缓冲分配、切换时序、退出恢复和 5.7K 解码待实测。

## 开发包

按 RAMFX 现役项目范围归档。含模块、主机构建及分片工具、USB 依赖源码、QEMU 交互脚本、测试、说明、最终真机包。排除 Pilot、历史构建、私有会话、原厂固件、相机运行库和个人素材。运行环境及固件样本需自备。Windows 使用 fx30.py，从项目根目录运行。WSL 中使用 LF 脚本，需 AArch64 GNU 工具链，原厂运行库根目录下须有 lib/libc.so.6 等。

    RAMFX_CL_RB_TEST=1 RAMFX_PB_EXACT=1 bash ramfx/build-r7-chunked.sh /path/to/camera-root /tmp/ramfx-new-package
    gcc -DRAMFX_AVDEC8K_TEST -DRAMFX_PB_EXACT -fsanitize=undefined,bounds -fno-sanitize-recover=all ramfx/tools/test-playback.c -o /tmp/pb-test
    /tmp/pb-test ramfx/evidence/local/record-setup/a6700-playback-601/av.bin
    python3 ramfx/tools/gen-pb-exact.py
    python3 ramfx/tools/playback601.py

最后一项另需 Unicorn 2、lm.bin 及参考验证脚本。不同工具链导致重建散列不同时应先审计差异，不要绕过校验。

## 真机反馈与离线复核（2026-12-21）

本整合版已在 FX30 投递成功，用户确认 OG geometry *。3840×2560 XAVC S 50p 机内播放约两帧后文件错误，25p、50p 均有画面压扁反馈。尚无片源确认电脑端表现，不将 25p 记作播放完全通过。不得把此结果外推到 5.7K 或 HS。

新增 playback601.py 的真实调用方检查。0x23bd24..0x23bd58 仍将 3840 和 2560 写入描述符 +0x32/+0x34，但 +0x26 为 2，与 UHD 16:9 一致。对 5760×3840 也得到 2。此处尚不能证明最终缩放窗口。0x2174ac..0x217508 及 0x21750c..0x217584 分段执行，片型 10..13 取第 0 行 7690×4320，17 取第 1 行 4096×2160。未模拟分配器，未确认真机 50p 实际片型。不要根据帧率猜测片型或盲改内存表。需要原始 MP4 和同名 M01.XML、电脑播放对照，再判定比例元数据、显示窗口和持续解码失败的来源。

## 新增真机结论

用户确认，机内回放前必须先切换到 **4K OG**。从 Stock 或仅启用回放补丁开始，会出现上下黑边和画面压缩。后续菜单应在 AVDEC8K 或 OG geometry 前检查当前 OG 状态，提示 `Enable 4K OG first`。

## 新增真机观察：5.7K 回放

用户反馈 5.7K 回放进入预览画面后定格，机身仍有响应，尚未确认是否能通过 MENU/LEFT 退出。这更像解码任务或显示提交等待，不能记作整机卡死，也不能视为 5.7K 播放成功。当前 AVDEC8K、geometry、格式分类和宽高比补丁没有证明 5.7K 的缓冲区分配和退出路径正确。
