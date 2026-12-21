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

WSL 使用 LF 脚本。RAMFX_PB_DIAG=1 RAMFX_CL_RB_TEST=1 bash ramfx/build-r7-chunked.sh qemu/output/dbg7 新空目录。保留历史 R7 哈希校验。fx30.py 默认包 real-camera-package-pbdiag-601，主模块 121304 字节，SHA-256 b3c66fc36484a67b1e93446dded1b490afeda8db49a863c4917b3fc39c32d3ad，触发库 0f90728fe85c7c7d1c961cd83273be5521472a1cf8572e82b60992680908431f。GLIBC 最高 2.17。分块 61440 + 59864。dry-run 模拟加载一次，服务文件残留零。原 latest 主模块 SHA-256 30c7ff65af85d3b01d0e0395243502e1a41c72190181f9b79e77e83f4514ac97，保留不覆盖。

## QEMU 实测

运行 ramfx-native-hd-os-20261221-192538-OG5e，重启 WSL 后等待 10 秒，开启 CL R/B 诊断及 power-save-off。ramfx.so SHA-256 为 6832b66e0d3933a205d436219707aec9b20a828ee6ab68d04053981f77730267。五个启动标志齐全，节能菜单显示 Off。44/56 可进入 RAMFX。imlog-001.txt 确认 RAW 3 行、Burst 5 行、CL 5 行、Video 5 行，Status 显示 HD 50p OGoff OSoff，确认记为 ACT_INFO。未调用录制或 CL 写入测试。

Playback 共确认 On 四次、Off 两次，包含重复及 LEFT/MENU 返回再进入。六次均 [PB-E04 @115000](evidence/playback-601-e04.png)，[日志](evidence/playback-601-im.log.txt) 中均为 expected=8 actual=0。映射与 pread 首字节一致，但不匹配 av-cam.bin。menu-root/system/av-cam.bin 散列与离线样本相同。失败在第一页站点标记之前，不能归因于数组越界。未证明模拟器是否装载对应物理页，不跳过校验。运行超过 326 秒未见 GUEST_EXCEPTION、Oops 或 panic。未覆盖 4K/5.7K 模式切换、解码与长时间播放。

## OG57 菜单修订版

首版诊断包真机反馈 PB read-only: Off，说明 av-cam 预检读到原厂状态。用户此前 5.7K REC 成功。No supported codec 是 Resolution 第四项把虚拟值 3 交给原厂三种分辨率表导致的菜单错误。旧 OG 第三项错误占用了 5.7K 的可见位置。新包 real-camera-package-og57-menu-601 取代上面的默认路径，SHA-256 46bef510b232fc9074c1fc0db8bb759b854bb5ce9db9b84757914aafdd875c58。仅 PAL XAVC S 4K 25p 允许从分辨率页跳到 OG 第三行，需再次确认。录制事务未变，Playback 仍只读。新包尚未上机。

playback601-lab.S 在 Unicorn 独立测试区执行，四处分支同一套代码覆盖 120 种尺寸，两个 OG 尺寸走 UHD 分类，其余 118 个保持原厂判定。测试依赖 WSL Ubuntu 的 AArch64 binutils。此区域不是相机可用地址。未部署到相机，不代表实际解码。
## AVDEC8K 通道独立真机测试版

独立包 real-camera-package-avdec8k-601，默认 fx30.py 仍指向只读包。构建参数 RAMFX_AVDEC8K_TEST=1 RAMFX_CL_RB_TEST=1 bash ramfx/build-r7-chunked.sh qemu/output/dbg7 新空目录。主模块 121304 字节，SHA-256 53fc74841ae1c2e34da1f72049220ea436d209e700aec46a59ae6c6156a8352c，触发库 25a62a9d63af7199a1c6b3a92517b232be9567ae1a09dce32c5c16e8705d83b2。GLIBC 2.17。分片 61440、59864。离线模拟加载一次、无残留。

加载本身不执行 AVDEC8K。只在机身 OG Playback 手动选择 AVDEC8K: On (test) 后尝试切换。先只读检查三页和数据，再按需检查缓存策略并重开映射，仅解码页和数据页可写。On 先切四个代码字，缓存同步后切换尺寸字。Off 反向操作。每字写前复核、写后读回，最后复核全表。拒绝未知及混合状态。测试不写 pbformat、pbaspect、libmpr；不包含 Unicorn 临时区代码。星号仅表示五个字读回一致，不能证明解码缓冲区可用。

测试前备份卡内素材，使用副本。冷启动确认旧 RAMFX 不在、固件 6.01。先停止录制、离开回放、等写卡结束。首次只测试 On → Off，不启动回放。确认 Off 后再试 On，依次用已知正常的短片和已有 5.7K 副本回看，退出回放后 Off。不要在录制、播放、缩略图读卡中切换。遇错误停止，记录屏幕提示。E10/E11 表示需冷启动。正常关机后断电冷启动并确认旧菜单消失。应用层回滚不能覆盖硬件卡死或断电。

主机测试用 gcc -DRAMFX_AVDEC8K_TEST -fsanitize=undefined,bounds -fno-sanitize-recover=all ramfx/tools/test-playback.c -o /tmp/dec-test，输入原厂 av.bin。十次逐字故障注入、重复开启关闭、混合状态拒绝及四页比对通过。测试用普通文件代替设备，不执行真机缓存指令。QEMU 之前在首个只读校验处即 E04，未验证此版硬件写入。
