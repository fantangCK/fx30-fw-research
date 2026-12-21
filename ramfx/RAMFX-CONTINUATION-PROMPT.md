# FX30 RAMFX 项目续接提示词（2026-12-21）

你正在继续维护 `E:\ProgramProject\Builder\fx30-fw-search` 中的 Sony ILME-FX30 6.01 RAMFX 项目。先阅读仓库 `AGENTS.md`。当前只处理 `ramfx/`，不得修改、构建或验证 `pilot/`，除非用户明确切换线路。

## 项目目标

RAMFX 是内存运行时菜单和补丁实验。USB 服务投递会临时写入服务分区，不能宣称整个导入过程零 Flash 写入。菜单、hook 和补丁驻留在 `im.elf` 运行内存。真机冷启动会清除 RAMFX。

保持以下菜单功能完整。

- RAW Settings
- Burst Settings
- Creative Looks
- OG Playback
- Video Settings
- Version
- Reset RAMFX

## 已确认真机事实

- FX30 固件 6.01，RAMFX 真机导入成功。
- 4K OG 25p 完整录制和机内回放正常。
- 5.7K OG 录制曾经成功，不能把它当作没有成功记录。
- 4K OG 50p 回放目前表现为点击后显示两帧，然后报告文件错误。
- 5.7K 回放可显示预览图，但随后画面定格。机身仍有响应，尚未证明是整机死机。
- 机内回放前必须先启用 4K OG。若从 Stock 直接进入回放，会出现上下黑边和内容压缩。
- 真机已确认 `AVDEC8K: On *` 和 `OG geometry *` 可以写入并读回。
- PAL 4K OG 25p 正常。NTSC 4K OG 和 NTSC 5.7K 尚未真机验证。
- 不能把 PAL 结果外推到 NTSC。

## 当前重要判断

- 4K OG 25p 是稳定基线，后续不能破坏。
- 当前 AVDEC8K 是 A7 IV 8K 解码通道移植，只证明了 4K OG 兼容路径。
- A6700 参考资料明确记录其 5.7K 片段不能机内回放，不能直接套用为 FX30 5.7K 解码方案。
- 5.7K 需要独立的解码缓冲区、分配器、片型选择和退出路径研究。
- 当前 pbaspect 将 3:2 素材归入普通 UHD 比例类别。必须先启用 4K OG 才能避免压缩，不能声称已经彻底修复显示几何。
- 仓库中的 `50p_relink` 仅适用于 FX30 6.00，不能移植到 6.01。6.01 应使用自身 L19 设计。
- 50p 两帧后文件错误应独立研究 50p 片型、解码缓冲和持续帧状态机。

## 当前菜单行为

- Still 下可预设 Movie 的 File Format、Resolution、Codec、Frame Rate 和 Quality。调用原厂 setter，并进行读回和失败恢复。
- Still 下启用 OG 后切换 Movie，原厂 Movie pipeline 才会接管。不要在回调里强制切换 Movie。
- `Prepare OG Playback` 会在 Still 下依次准备 4K OG、AVDEC8K 和 OG geometry，显示 `OG playback prepared`。用户随后手动切到 Movie。
- `Reset RAMFX` 会按顺序关闭回放补丁、恢复 OG Stock、关闭 OS、恢复 CL Stock、RAW Uncompressed 和 Burst Single。
- Playback 菜单在非 4K OG 状态下应提示 `Enable 4K OG first`。

## 当前源码重点

- `ramfx/modules/menu/native-menu.c`
- `ramfx/modules/menu/og4-playback.c`
- `ramfx/modules/menu/avdec8k-test.inc`
- `ramfx/modules/menu/pb-geometry.inc`
- `ramfx/modules/menu/pb-geometry-write.inc`
- `ramfx/modules/menu/pb-data.h`
- `ramfx/modules/menu/pb-exact.h`
- `ramfx/modules/menu/og4-profile.c`
- `ramfx/modules/features/record-setup.c`
- `ramfx/modules/features/og.c`
- `ramfx/tools/playback601.py`
- `ramfx/tools/test-playback.c`
- `ramfx/tools/test-full-package.py`
- `ramfx/OGPLAY-601.md`

## 已完成的静态验证

- Playback 数组容量从固定 4 修复为按最长站点表容量，覆盖 5、4、10 个站点。
- AVDEC8K 逐字写入、读回、故障注入和回滚测试通过。
- Geometry 62 个字、124 次故障回滚测试通过。
- FX30 6.01 原始 av-cam 二进制的 270 组尺寸分类测试通过。
- `python ramfx/tools/test-full-package.py` 通过。
- GLIBC 最高版本为 2.17。
- QEMU 曾在首个原厂 guard 字节处返回 `PB-E04 @115000`，用户要求停止继续 QEMU，因此后续以静态和真机测试为主。

## 当前完整真机包

目录为 `ramfx/real-camera-package-ogplay-still-601/`。

- 主模块 SHA-256 `c96418aced2f444fb779e57619609a85bb1728fc14a0ebf06603646cd8f75876`
- 触发库 SHA-256 `29a2aba8205032c6c85b189c83710614ccb511b3bad0340cbe3df5bca210ad39`
- 分片大小 61440 和 59864 字节
- `fx30.py` 默认指向此包
- 已成功投递真机，分片读回、触发器加载和清理均通过

## 构建命令

在 WSL Ubuntu、原生 ext4 路径中执行。构建前按用户要求完整重启 WSL。

```bash
wsl --shutdown
sleep 10
RAMFX_CL_RB_TEST=1 RAMFX_PB_EXACT=1 bash ramfx/build-r7-chunked.sh /path/to/qemu/output/dbg7 /tmp/ramfx-package
python fx30.py load-ramfx-chunked --dry-run
python ramfx/tools/test-full-package.py
```

真机投递前必须确认相机为 ILME-FX30、固件 6.01、MSC 模式，并先冷启动清除旧 RAMFX。不要自动上传，除非用户明确授权。

## 下一步优先级

1. 保持 4K OG 25p 回放不变。
2. 定位 4K OG 50p 两帧后文件错误的片型和解码状态。
3. 研究 FX30 6.01 的独立 50p 回放路径，不能使用 6.00 relink。
4. 研究 5.7K 独立解码分配和退出路径，不能继续扩大 4K AVDEC8K 补丁。
5. 分别验证 PAL 和 NTSC，不能互相推断。
6. 继续保留 Reset RAMFX 和 Still 预设 Movie 参数。
7. 每次真机修改前保存当前可回退包，记录模块和触发器 SHA-256。

## 交付纪律

每轮汇报实际发现、是否证实根因、修改文件、静态测试结果、真机结果、包 SHA-256、分片数量、尚未验证功能和恢复方式。不要把菜单显示、补丁读回或预览图显示宣称为完整解码成功。
