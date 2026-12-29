# RAMFX Playback / R8 PB 统一记录

历史 R8/PB 记录已合并，当前构建入口以 `../build-package.sh` 为准。

> 注：文中 `evidence/`、`og-clips-audit.json` 等链接指向未入库的本地证据文件，仅作历史线索保留。

## R8-PB-Beta.md

# R8 PB Beta · FX30 6.01

本候选版只处理回放配置，未解决或验证真机持续解码。默认 R8 包不变。候选版使用独立目录 `ramfx/prebuilt/fx30-6.01-r8-pb-beta`。切勿热叠加不同包。退出时关闭 Playback，再回 Standard。若操作异常，停止测试，正常关机后冷启动，核对原厂设置。清理临时文件与撤销已生效设置是两件事。

## 样片证据

[逐片记录](og-clips-audit.json) 由 `python ramfx/tools/audit-og-clips.py dumps/og` 生成。FFmpeg 严格解码六段共 744 帧。DTS 连续，排序后 PTS 连续。C0577、C0578 的 H.264 Level 6.0 与 XML 中的 L52 不一致。C0580 为 Level 6.1，XML 写 L51、3840×2560，实际帧为 5760×3840。没有证据表明修改 XML 能修复解码，原片及 XML 均未改动。

## 机内路径

- 4K OG 25p 与 50p 使用相同尺寸。保持原来 25p 录制配置进行对照，不开放 50p 录制开关。以 4K OG 和 Playback On 分别检查 C0576、C0577、C0578，记录播放到末尾、退出、再次打开的结果。
- 5.7K 样片 C0580 需使用 5.7K OG 自身的 libmpr 校验表。候选版允许在已准备的 5.7K OG 下开启 Playback。两种配置不能混用。此变更仅解除前置校验冲突，没有分配新的硬件解码缓冲。5.7K 仍有定格风险。
- 6.01 离线执行表明，0x2286a8 的输入 +0x10 与生成的 +0x54 是不同字段。0x2174ac 读取前者。将 +0x54 的 10–13 直接作为 +0x10 不足以证明 50p 通道。相同生成值 11 可走不同表行。下一步需真机故障时的 +0x10、+0x54、解码器返回码及首个错误日志。现有 playback-601-im.log.txt 只记录了早期映射保护拒绝。

## 校验

`python ramfx/tools/playback601.py` 覆盖匹配与错误配置、格式分类和通道选择。菜单测试覆盖已准备和已切换模式。文件夹具通过 124 次几何与 10 次解码器失败回滚。离线传输模拟通过。无真机或 QEMU 播放验收。

| 文件 | SHA-256 |
|---|---|
| ramfx-menu.so | ef1edad9c3942167c327b27e8a5f6adb2ce31a3c74a6530ec8322920c9386055 |
| ramfx-trigger.so | 8f4129c8f32ae53a4cccefe84cedb977fcdf858659b6f3fad8313dc01e8fdedf |
| RAMFX-R8-PB-Beta-601.zip | ac03a853d5928db5b6803003ff47283622806cc044804822e25b75b2b17783fa |


## R8-PB4.md

# RAMFX R8 · FX30 6.01

本轮到此封版。仅分块导入。System 只保留 Fan Control 和 Reset。发布包不含跟踪菜单、测试版本标签和采样线程。Windows 默认入口为 RAMFX-Menu.cmd。

## 当前使用范围

停止录制后，选择 PAL、XAVC S 4K、25p。在 Still 的 Video Mode 选择 4K OG+PB 或 5.7K OG Beta，准备完成再切 Movie。4K 自动启用回放辅助，切到 5.7K 或 Standard 时自动撤销。5.7K 只提供录制，建议在电脑回看。若仍加载旧版，先冷启动再导入。

## 问题清单

| 项目 | 结果及处理 |
|---|---|
| 4K OG 25p | 前一测试版真机能正常播至结束。本版保留 PB，尚未真机回归。 |
| 4K OG 50p | 常速约 1～2 秒报文件错误，可退出。快进可用，原因未定。本版限制 OG 入口为 25p，无法阻止从相册选择已有 50p 文件。 |
| 5.7K 25p | 机内回放定格未解决。本版取消 PB，跳过该配置的 libmpr 回放修改。录制仍为 Beta。 |
| 5.7K 50p | 未开放，暂停开发。 |
| Standard 回放 | 用户报告画面压缩，暂缓处理。 |
| Reset | 曾出现 CL rest failed，尚无完整复测结果。失败时可能只恢复部分项目，需核对 Looks、视频模式和风扇设置。 |
| 模式切换 | Still 与 Movie 仍需手动切换。两种 OG 在 Still 准备状态可直接切换，撤销失败时停止切换。 |
| 其他功能 | HD OS、无压缩 RAW、风扇实效及设置持久性未在本包重新验收。 |

## 内部复盘

50p 的 Test 6 记录为 State 00000127、V00001200、P3、N38、E0>0 S0。状态依次为 1、2、7。P3 是状态 2 的采样次数，N38 是有效对象采样数，均不代表帧数。未观察到非零事件码，不能据此确定故障所在。25p 对照记录为 00120012、T1/942。暂不继续追踪。

本包已完成交叉编译、96 种录制条件检查、分块与触发库校验、离线传输及清理模拟。尚未进行本包的 QEMU 或真机验收。后续优先复测 4K 25p、4K 与 5.7K 双向切换、5.7K 录制出片和 Reset。


## playback-601-diagnostic.md

[历史诊断触发器校验值](archive/playback-601/ramfx-trigger.so.sha256)（原根目录文件，来自 `5898049`，非现行正式包）。

# FX30 6.01 RAMFX R7 OG57 回放诊断版（2026-12-21）

本版仅检查 av-cam 回放表。On、Off 都只读，不能切换解码器。进入时尚未检查，无星号。确认后显示最近一次完整读回的状态或错误。其他 RAMFX 功能仍可写入。旧版 4K OG 回放正常和 5.7K 录制成功均有用户反馈，尚无对应实测模块 SHA，不能推断此包已经过真机测试。

## 已定位的问题

旧 do_code 每页只有 4 个元素，实际为 5、4、10。第一页越界可能覆盖下一行，第三页会覆盖 do_data 及相邻存储。只读校验也会填表。此缺陷已证实，真机卡死的直接原因仍未知。容量现在从最长表推导，编译期校验布局，运行时逐表核对数量。旧入口要求每次都从相反状态开始，重复操作会报错。新入口一次读出所有站点，拒绝混合状态。写入和回滚仅在文件夹具测试中编译，夹具不模拟硬件缓存。

设备日志以 RAMFX_PB 为前缀，查看 /tmp/im.log。E01 初始化或数量、E02 读取、E03 映射、E04 代码页保护、E05 站点、E06 数据、E07 混合。出现异常停止尝试，保留日志及模块散列。混合状态勿再叠加其他模块，按正常流程关机后冷启动。真机读物理内存仍可能阻塞，服务投递也可能临时写服务分区。

## 离线证据

- 在 Ubuntu 仓库根目录编译 gcc -fsanitize=undefined,bounds -fno-sanitize-recover=all ramfx/tools/test-playback.c -o /tmp/test-pb，再运行 /tmp/test-pb ramfx/evidence/local/record-setup/a6700-playback-601/av.bin。原厂、重复启停、撤销、逐个 19 站点混合及未知值、保护字节和读失败通过。
- python ramfx/tools/playback601.py 使用 Unicorn 2，本地 av.bin 和 lm.bin 均核对 SHA。按现役压缩表重放 libmpr 字节，执行 CompareResolution、PlaybackValidator、pbformat、pbaspect、NRT 和解码通道传参分支。参考 [A6700 的三组设计](https://github.com/ArcaneLantern/a6700-open-gate-test/tree/8ba91001ef3a333b0f13de5e3f4e716e48251ee1/windows/tools/modding/designs) 针对 3840×2560。FX30 取址来自自身 6.01。
- 3840×2560 仅在 OG4 表下使 Validator 输出 1，5760×3840 仅在 OG57 表下输出 1。另一配置留下哨兵值。OG57 的 CompareResolution 还会把 5760×3839 和 5760×2160 纳入类 2，旧 PB 表把两者都送入格式 23、比例 2。按精确宽高分别选择两套结果的离线模型通过，尚未接入运行时。旧 PB 还改变了 7680×4320 分支。
- 两处通道参数从 0x47d/0x47f 变为 0x47c/0x47e。未进入分配器，不能证明缓冲区足够、能解码或退出能恢复。NRT 以 3840×2160 输入得 5760×3840，OG57 表下用 HD 输入却得 5760×1080。这是合成输入，尚无真机样片可核对 MP4、M01.XML、MEDIAPRO.XML，三者不可相互替代。
- r7-record-isolation-601/matrix.log 的 Still 安装、Movie 检查属于旧版 no playback 夹具。现役 og4-profile.c 限 Movie，尚无同版本真机证据可决定反转。未改录制参数和模式判断。

## 构建

WSL 使用 LF 脚本。RAMFX_PB_DIAG=1 RAMFX_CL_RB_TEST=1 bash ramfx/build-package.sh qemu/output/dbg7 新空目录。保留历史 R7 哈希校验。fx30.py 默认包 real-camera-package-pbdiag-601，主模块 121304 字节，SHA-256 b3c66fc36484a67b1e93446dded1b490afeda8db49a863c4917b3fc39c32d3ad，触发库 0f90728fe85c7c7d1c961cd83273be5521472a1cf8572e82b60992680908431f。GLIBC 最高 2.17。分块 61440 + 59864。dry-run 模拟加载一次，服务文件残留零。原 latest 主模块 SHA-256 30c7ff65af85d3b01d0e0395243502e1a41c72190181f9b79e77e83f4514ac97，保留不覆盖。

## QEMU 实测

运行 ramfx-native-hd-os-20261221-192538-OG5e，重启 WSL 后等待 10 秒，开启 CL R/B 诊断及 power-save-off。ramfx.so SHA-256 为 6832b66e0d3933a205d436219707aec9b20a828ee6ab68d04053981f77730267。五个启动标志齐全，节能菜单显示 Off。44/56 可进入 RAMFX。imlog-001.txt 确认 RAW 3 行、Burst 5 行、CL 5 行、Video 5 行，Status 显示 HD 50p OGoff OSoff，确认记为 ACT_INFO。未调用录制或 CL 写入测试。

Playback 共确认 On 四次、Off 两次，包含重复及 LEFT/MENU 返回再进入。六次均 [PB-E04 @115000](evidence/playback-601-e04.png)，[日志](evidence/playback-601-im.log.txt) 中均为 expected=8 actual=0。映射与 pread 首字节一致，但不匹配 av-cam.bin。menu-root/system/av-cam.bin 散列与离线样本相同。失败在第一页站点标记之前，不能归因于数组越界。未证明模拟器是否装载对应物理页，不跳过校验。运行超过 326 秒未见 GUEST_EXCEPTION、Oops 或 panic。未覆盖 4K/5.7K 模式切换、解码与长时间播放。

## OG57 菜单修订版

首版诊断包真机反馈 PB read-only: Off，说明 av-cam 预检读到原厂状态。用户此前 5.7K REC 成功。No supported codec 是 Resolution 第四项把虚拟值 3 交给原厂三种分辨率表导致的菜单错误。旧 OG 第三项错误占用了 5.7K 的可见位置。新包 real-camera-package-og57-menu-601 取代上面的默认路径，SHA-256 46bef510b232fc9074c1fc0db8bb759b854bb5ce9db9b84757914aafdd875c58。仅 PAL XAVC S 4K 25p 允许从分辨率页跳到 OG 第三行，需再次确认。录制事务未变，Playback 仍只读。新包尚未上机。

playback601-lab.S 在 Unicorn 独立测试区执行，四处分支同一套代码覆盖 120 种尺寸，两个 OG 尺寸走 UHD 分类，其余 118 个保持原厂判定。测试依赖 WSL Ubuntu 的 AArch64 binutils。此区域不是相机可用地址。未部署到相机，不代表实际解码。
## AVDEC8K 通道独立真机测试版

独立包 real-camera-package-avdec8k-601，默认 fx30.py 仍指向只读包。构建参数 RAMFX_AVDEC8K_TEST=1 RAMFX_CL_RB_TEST=1 bash ramfx/build-package.sh qemu/output/dbg7 新空目录。主模块 121304 字节，SHA-256 53fc74841ae1c2e34da1f72049220ea436d209e700aec46a59ae6c6156a8352c，触发库 25a62a9d63af7199a1c6b3a92517b232be9567ae1a09dce32c5c16e8705d83b2。GLIBC 2.17。分片 61440、59864。离线模拟加载一次、无残留。

加载本身不执行 AVDEC8K。只在机身 OG Playback 手动选择 AVDEC8K: On (test) 后尝试切换。先只读检查三页和数据，再按需检查缓存策略并重开映射，仅解码页和数据页可写。On 先切四个代码字，缓存同步后切换尺寸字。Off 反向操作。每字写前复核、写后读回，最后复核全表。拒绝未知及混合状态。测试不写 pbformat、pbaspect、libmpr；不包含 Unicorn 临时区代码。星号仅表示五个字读回一致，不能证明解码缓冲区可用。

测试前备份卡内素材，使用副本。冷启动确认旧 RAMFX 不在、固件 6.01。先停止录制、离开回放、等写卡结束。首次只测试 On → Off，不启动回放。确认 Off 后再试 On，依次用已知正常的短片和已有 5.7K 副本回看，退出回放后 Off。不要在录制、播放、缩略图读卡中切换。遇错误停止，记录屏幕提示。E10/E11 表示需冷启动。正常关机后断电冷启动并确认旧菜单消失。应用层回滚不能覆盖硬件卡死或断电。

主机测试用 gcc -DRAMFX_AVDEC8K_TEST -fsanitize=undefined,bounds -fno-sanitize-recover=all ramfx/tools/test-playback.c -o /tmp/dec-test，输入原厂 av.bin。十次逐字故障注入、重复开启关闭、混合状态拒绝及四页比对通过。测试用普通文件代替设备，不执行真机缓存指令。QEMU 之前在首个只读校验处即 E04，未验证此版硬件写入。


## OGPLAY-601.md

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

    RAMFX_CL_RB_TEST=1 RAMFX_PB_EXACT=1 bash ramfx/build-package.sh /path/to/camera-root /tmp/ramfx-new-package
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

用户反馈 5.7K 回放进入预览画面后定格。早期记录为"机身仍有响应，不能记作整机卡死"，**2026-12-24 用户真机实证纠正：是死机**，只能拔电池。拔电池 = ramfx 补丁全丢 = 拍摄中途须重新 USB 部署并重开 OG，误点一次的现场成本很高。当前 AVDEC8K、geometry、格式分类和宽高比补丁没有证明 5.7K 的缓冲区分配和退出路径正确。该研究线已按用户决定关闭（见 og-os-support-matrix.md §3.3）；已证定格现场为纯原厂解码器、与 4K PB 无关。

## 重启残留恢复（2026-12-25）

Warm boot/关机重开后，av-cam 补丁字节可能仍在而模块逻辑状态已重置。Reset/恢复 Video 现在先用只读 `ramfx_playback_peek()` 读取 live 状态：全 stock 清理状态；仍是 target 则走原有有序开关；失败或状态混合时用 `ramfx_playback_normalize_stock()` 按 geometry→decoder 顺序逐字恢复 stock。恢复只接受 stock/target 两种字节，未知字节不写并保留现场；playback 失败不再阻断 OG/OS 的 Stock 恢复。该行为只在 `RAMFX_PB_EXACT + RAMFX_AVDEC8K_TEST` 构建中启用，真机仍需验证断电/重启后的完整链路。
