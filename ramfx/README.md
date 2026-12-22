# FX30 RAMFX

> R8 分块发布包，适用 FX30 6.01。[已知问题和验收记录](R8-PB4.md)。已通过宿主测试和离线传输模拟，本包尚未在 QEMU 或真机上验收。

| 一级入口 | 操作 |
|---|---|
| Video Mode | Standard、4K OG+PB、5.7K OG Beta、HD OS Beta。星号标记当前值，减号标记受限项。 |
| Recording | 分辨率、编码、帧率、码率、制式。制式只读，前三项需 Standard。 |
| Looks | Original、FL2/FL3、Fujifilm、Leica。 |
| RAW Type | Uncompressed 仅允许 Single，另有 Lossless、Compressed。 |
| Drive | Single、Hi+、Hi、Mid、Lo。检测到无压缩 RAW 时阻止连拍。 |
| System | Fan Control、Reset。Reset 默认 Cancel，确认后先恢复本次会话首次调整前的风扇策略，再检查静态拍摄条件、关闭回放、OG、OS，恢复 Original、Single、Uncompressed。失败时停止，前面已成功的步骤可能保留。 |

源码构建的菜单在 System → Fan Control 提供 Auto、Minimum、Off in Rec、Always Off。选择 Always Off 后默认停在 Cancel，需另选 Overheat Risk: Confirm。关闭风扇可能导致过热。星号仅表示原厂设置读回值，不能证明风扇停转。跨重启持久性未验证，退出前可手动选回 Auto。旧预编译包和旧 QEMU 快照不包含此改动。

OG 入口要求 PAL、XAVC S 4K、25p。在 Still 准备好后手动切 Movie。播放辅助随 4K OG 自动启停。5.7K 仅录制。HD OS 需要 Movie、XAVC S HD 及 PAL 50p 或 NTSC 59.94p。菜单检查不能替代实际录制验证，请停止录制后操作。

RAMFX 是独立的 FX30 6.01 QEMU 运行时菜单实验：借鉴 Wildcard 的原生菜单思路，不依赖外部模块框架或固件补丁。菜单安装和 hook 只存在于进程内存；RAW/Burst 功能项调用原厂 setter，因此设置本身按原厂路径处理，不能简单等同为“拔电即恢复”。

它不写固件、PDT/BK4 或 SD 配置。真机入口是普通 USB 服务会话的临时 libJit 投递：服务分区文件会同会话删除，菜单/hook 只驻留在 `im.elf` RAM；这不是严格零 flash 写入。

**与 pilot 的边界**：ramfx 不加载、不构建、不维护 `pilot/` 模块；OG/超采和
Pilot 框架菜单归 `pilot/`。pilot 文件只可作为外部证据参考，除非用户明确要求
pilot 线，ramfx 工作成果不得写入 `pilot/`。`ramfx/start.sh` 会主动移除测试
rootfs 中可能残留的 pilot framework artifact，这是隔离措施，不是对 pilot 的依赖。

## 目录结构（ramfx 模块化）

```
ramfx/
  modules/
    menu/         native-menu.c      RAMFX 原生菜单（RAW/Burst/Looks 两级 pseudo 嵌套）
    features/                         正式功能实现（RAW、Burst、Looks、OG、HD-OS 等）
      camera/og-menu/                 OG 菜单与录制实现
      camera/hd-os/                   HD-OS 实现
      capture/playback/               回放与几何数据
  experiments/
    puremem/                         独立的纯内存录制设置实验
    rawgate/      wildcard-fx30.c    终端 RAW 门控实验件
  probes/
    cpprobe/      cp-probe.c         CP DMA 只读探针（CL-2 验证，QEMU 已结案：sen_dma 不通）
    layoutprobe/  probe-menu.c       QEMU-only 菜单布局探针
  menu/diagnostics/                    菜单诊断与实验片段
  tools/          宿主侧分析脚本（内存扫描/gamma 桥梁/矩阵验证/菜单调查）
  evidence/       扫描样本、imlog、帧截图、侦察文档
  build-camera.sh  交叉编译（GLIBC ≤2.17 红线）
  start.sh        QEMU 实验启动器
```

正式模块目录带 `module.json` 描述，`camera` 标记真机资格：
仅 `modules/menu` 为 true；`experiments/` 和 `probes/` 下内容永不进入真机构建。

## 当前进展（2026-12-22）

- 已完成：正式 `menu` 模块与 `features/` 功能源码的交叉编译入口整理。
- 已完成：`puremem`、`rawgate` 移入 `experiments/`，`cpprobe`、`layoutprobe` 移入 `probes/`；这些目录不会被 `build-camera.sh` 打包。
- 已完成：RAW 菜单、连拍限制、Creative Look、OG/HD-OS 菜单路径的 QEMU 运行时验证；正式包默认关闭 Diagnostics。
- 已确认：RAW 实际编码已完成验证；仍需单独记录和维护真机出片验收证据。
- 已知限制：风扇策略跨重启持久性仍需真机验收；QEMU 验证不能替代真机验收。
- 维护纪律：`ramfx/` 与 `pilot/` 分离，除非明确要求，不跨目录构建或修改。

## 预编译包与真机服务载荷

默认目录为 `ramfx/prebuilt/fx30-6.01-r8-pb4`。完整模块用于比对分片重组结果，传输只走分块路径。先冷启动确认旧菜单已退出，再选择其他版本。清理中断残留时必须指定当次使用的包。

```powershell
python fx30.py load-ramfx-chunked --dry-run
python fx30.py export-ramfx R8-export
```

FX30 6.01 PAL 的 HS 4K 50p OG 可单独准备。使用仓库 `.venv` 的 Python：

```powershell
.\.venv\Scripts\python.exe tools/fx30_ramfx_og50p.py apply --dry-run
.\.venv\Scripts\python.exe tools/fx30_ramfx_og50p.py apply --selftest
.\.venv\Scripts\python.exe tools/fx30_ramfx_og50p.py apply
```

该入口复用上游 FX30 kit 的单会话检查、上传、结果读回和清理，在
`L5 → L16 → N100 → S16` 中把 N100 映射为 runner 的 `N19` 步骤键；
N100 实际载荷为 40,680 字节，单包上传即可。仅在补丁应用完成后选择原机
PAL / XAVC HS 4K / 50p / 4:2:0 10-bit。该主机流程与 RAMFX 菜单运行时
开关独立，断电后需重新应用；参考工程未验证两档共存或菜单内切换。
`putback` 使用 S17、N101、L17、L6 清理对应内存步骤。
外部 OG 50p 生效期间不要在 RAMFX 的 Recording Setup 或 Quality 中改变
格式、帧率、码率；先执行 `putback` 或彻底断电复位。当前菜单载荷尚不能
识别外部四步补丁，不能把它的 Stock 标记作为外部补丁已撤销的证据。

主菜单第 8 项提供分块校验、导入及残留清理。每片写入后读回，最后传输触发库，同一会话清除临时文件。清理残留不会卸载运行中的菜单。

边界：载荷文件会短暂写入服务分区 flash；菜单结构、hook 与 puremem 监视线程在 RAM。RAW/Burst/OG/OS 行被选中时会调用原厂 setter 或 puremem 路径，设置本身可能按索尼正常路径持久化。

## 维护者构建

```bash
bash ramfx/build-package.sh CAMERA_LIB_ROOT OUTPUT_DIR
```

默认构建不包含 Diagnostics。需要排查 Looks 时，指定单独的空输出目录，使用以下命令。

```bash
bash ramfx/build-package.sh --diagnostics CAMERA_LIB_ROOT DIAG_OUTPUT_DIR
```

在 System → Diagnostics 查看第二行。它显示最近一次实际应用或恢复 Looks 的结果，失败时保留出错阶段，无需启动回放跟踪。此参数不开放 50p、5.7K 回放或测试滤镜。直接调用 build-camera.sh 时可设置 RAMFX_DIAGNOSTICS=1。

只编译 `camera: true` 的模块，产物按模块命名（`ramfx-menu.so`），
soname 同步区分，避免与 QEMU 探针构建混淆。构建内嵌硬门：
引用 GLIBC_2.18+ 符号的产物直接删除并失败（真机 glibc 2.25）。
QEMU 模块是互斥的 LD_PRELOAD 载荷变体，
构建时由 `--layout-probe/--entry-preview/--native-menu/--native-menu-late/--service-shim/--cp-probe` 选择，
产物统一为 `ramfx.so`（soname 相同，一次实验只装一个）。`build-camera.sh` 生成的真机服务载荷不是 LD_PRELOAD 变体。

## 运行

新开 QEMU 实验前按仓库约定先完整重启 WSL。进入 Ubuntu，以 root 在仓库根目录运行：

```bash
bash ramfx/start.sh                  # 默认恢复中文 RAMFX 菜单并打开 Web 服务
bash ramfx/start.sh --prepare-only   # 只打包，不启动
bash ramfx/start.sh --runtime        # 旧的终端 RAW 门控实验
bash ramfx/start.sh --entry-preview  # 只验证入口可见
bash ramfx/start.sh --native-menu --web # 用最新模块冷启动，只走首次向导
bash ramfx/start.sh --native-menu-late   # 初始化后 20 秒晚期发布对照
bash ramfx/start.sh --service-qemu       # 模拟服务 dlopen/dlclose 生命周期
```

默认冷启动引导只选择 English、确认并返回拍摄界面。省电菜单流程仅在显式传入 `--power-save-off` 时执行。恢复已有菜单快照时跳过引导。使用 `--no-bootseq` 可手动设置语言；
相机落在出厂首次向导属正常（Backup 不持久，见 RAMFX-HANDOFF.md §2）。
会话交接与新 AI 开场提示词：[RAMFX-HANDOFF.md](RAMFX-HANDOFF.md)。

已有 QEMU 正在运行时，启动模式会拒绝执行。测试 initrd 使用经 SHA-256 校验的原厂 `appFw.so` 和 CP 镜像；不会修改已有测试卡、guest root 或 `ui.cpio`。guest `/proc` 线程扫描默认关闭；只有明确诊断需要时才加 `--thread-probe`（旧拼写 `--no-thread-probe` 仍接受但已是默认行为）。

## 恢复菜单现场

在 WSL 重启后运行 `bash ramfx/start.sh`，从
`/root/ramfx-build/menu-checkpoint` 恢复。也可用 `--restore <checkpoint目录>`
指定另一份快照。保存时在所需画面向 `/tmp/navq/` 投递内容为 `RAMFX_SAVE` 的队列文件。
导航器在本次运行目录创建 `checkpoint/`，日志出现 `RAMFX_SAVED` 表示写完。
在首次配置的机器上，用 `ln -s /完整运行目录/checkpoint /root/ramfx-build/menu-checkpoint` 将已验证的快照设为默认入口。
保留 `initrd.path` 指向的原始 initrd；恢复时会校验内核、initrd、设备树和 QEMU，并恢复四个索尼硬件定时器。
快照保存当时运行的模块，修改菜单代码后需要冷启动并重新保存。

## 原生菜单行为

R7 真机候选包的 Creative Looks 提供 Stock、FL2-FL3 Lmat、Fujifilm Lmat 和 Leica Lmat。选择后校验 CP 原厂矩阵与当前索引，写入辅助槽并读回，成功后更新菜单。Stock 恢复索引和空槽。此版本只处理 Lmat，Gamma、Chroma、机内刷新及成片效果尚待实测。用 `python ramfx/r7-candidate/gen-cl-data.py <七页采样目录>` 重建矩阵表。

- `--entry-preview` 只发布 `44/56 操作カスタマイズ` 中的 RAMFX 行，不注册子菜单；不要在该行按 Enter。
- `--native-menu` 注册 `RAMFX` 子菜单（两级 pseudo-三级：分类页→行页）。上下键选择，ENTER 调用原厂 setter；读回成功后返回父页。MENU 或 LEFT 逐级返回（叶级→分类页，分类页→关列表），不写设置。`*` 表示当前值。产物名 `ramfx.so`。
- R7 Open Gate 支持 PAL 的 XAVC S 4K 25p/50p 和 XAVC HS 4K 50p。HS 只开放 4:2:0 10-bit 的 150M/75M/45M；HEVC 4:2:2 50p 有开录重启证据，不开放。XAVC S 25p 可选 60M/100M 4:2:0 或 140M 4:2:2，50p 可选 150M 4:2:0 或 200M 4:2:2。星号依据当前设置读回。Proxy、S&Q、NTSC 或未知格式会拒绝启用。启用 OG 时 R7 会 hook 原厂文件格式、S/HS 4K 帧率和 HS 50p 质量 setter：拒绝格式变更、拒绝除 25p/50p 外的帧率（包括 100p/120p），并拒绝 HS 4:2:2。Stock 先回滚 OG 事务，再恢复这些 setter。该 guard 覆盖经这些 setter 的原厂菜单/FN 路径，但不能证明覆盖所有直接写状态或物理模式转盘路径。
- 原机 Recording Setup 的帧率列表按当前 TV System 和格式显示：PAL 可选 50p/100p，NTSC 可选 59.94p/119.88p；提交仍调用原厂 setter 并读回。它只改变原机录制设置，不安装 OG 画面补丁。
- OG 50p 已有独立的 FX30 6.01 PAL 真机证据：XAVC HS 4K 50p、4:2:0 10-bit，以 L5 + L16 + N100 + S16 四步 RAM 补丁录得 3840×2560 成片；[证据与载荷](https://github.com/t2r05/fx30-senser-map/tree/research/og50p-fx30-601/og50p-fx30-601)。R7 菜单已把同一 6.01 原生 N100 encoder 设计并入事务，并额外包含 NRT/playback 行；该证据不覆盖 HEVC 4:2:2 10-bit 50p 或 60/100/120p OG。
- **历史设计记录（不代表现役包或真机验收）** 5.7K OG（5760×3840，XAVC S 4K 25p，测试入口）已并入 R7 菜单第三行"OG: 5.7K 25p (test)"：og57n sensor（仅 site0/1 第一级 scaler 目标与 4K OG 不同）+ og57cp 五词输出事务（L57：尺寸 5760×3840、内存 id 0x43f、四单元计数）+ ogfile57r300m1_v4 编码器（296+14 站点，双核，无 B 帧，MP4 头 5760×3840）。与 4K OG 互斥，激活时帧率 guard 锁死 25p。当时尚无真机运行记录；失败预期为开录重启或文件损坏，拔电池 10 秒恢复。5.7K 片段不能机内回放。5.7K XML/回放兼容（实验，未真机验证）：NRT hook 宽高校正为 5760×3840（0x250298/0x2502b8 仅在 5.7K blob）；pbformat 闲置 7680 类改造为 5760 分支归入 format 23；pbaspect 高度门放宽为 ≥2160 全接受 + 宽度 5760 并入 3840 处理（错误日志调用被丢弃，DCI 路径保留）；libmpr cmp_res 宽度等值中性化、L4 验证器改 5760×3840（均仅 5.7K blob，回放需 5.7K 模式激活）。videoCodec 名称仍是 3840_2160（查找键修复会破 Device 元素，上游已知未解）。L57 guard 覆盖为行内子集（缺少 0x498 行等三个邻行校验）。
- **历史设计记录（不代表现役包或真机验收）** 机内回放修复已补齐为完整四件套（移植自 @resaviews 的 A6700 移植）：avdec8k 解码通道重定向（内核页 0x217000）+ pbformat 格式分类放宽（av-cam 0x115dbc，b.ne→b.cc，3840 宽允许高度≥2160）+ pbaspect 宽高比路径（av-cam 0x23e0f0/f4，接受 2560 行走 2160 行类）+ libmpr CompareResolution 验证（0x17febc，cset eq→hs）。这对应"能开播但播一会儿崩"的症状——解码通道打开但缓冲/几何分类不一致。旧版只有 avdec8k 一件，25p 能播是侥幸。
- Oversampling 分列参考项目在 6.01 实拍的 1080p 59.94p（NTSC）和 50p（PAL）。两项在 RAMFX 中显示参考信息。2K 2048×1080 输出仍待验证。见 [1080p 超采样记录](../reference/fx30-open-gate-test/contrib/fx30-6.01-1080p-oversample/README.md)。
- RAW 提供 `Lossless`、`Compressed`、`Uncompressed`；只改主槽 `0x387`，不切换 File Format，双槽上下文不写。
- Burst 提供 `Hi+`、`Hi`、`Mid`、`Lo` 和 `Drive: Single`；只在静态照片模式提交，Drive 仅在 Single/Continuous 间切换。
- 原厂 setter 可以按正常路径持久化。测试后应把 RAW/Burst 改回进入前的值；进程重启只能移除 RAMFX 菜单和 hook，不能作为设置回滚手段。

## 当前验证状态

QEMU 已验证：

- `--native-menu-late`：菜单在 `Application_System_Init` 之后 20 秒发布，仍能进入并处理列表事件（[imlog](evidence/native-menu-late-imlog.txt)）。
- `--service-qemu`：真实服务载荷经 shim `dlopen`、constructor、外层 `dlclose` 后报告 `install=PUBLISHED pin=self-reference+nodelete`，随后仍能进入菜单并到达 `VIEW_READY`（[imlog](evidence/service-qemu-dlclose-imlog.txt)）。
- RAMFX 入口、子页、返回和重进。
- RAW getter/setter 读回链：`5 → 1 → 0 → 5`。
- Burst 部分档位读回链：Hi+ `0/0 → 1/0`、Hi `1/0 → 1/1`，以及一轮 `0/0 → 1/3 → 0/3`。
- `IMLOG` 串口提取链和按键两边沿回执。

未验证或未通过：

- Mid 档位在一次提交前遇到已知 QEMU 基线 `mm/slab.c:2984`，不能计为通过。
- QEMU 无 CMOS，不能验证 ARW 编码、位深、连拍帧率、缓冲或写卡影响。
- `0x1100` 是否由后续通知/规则引擎联动仍未动态确认。
- 用户已报告一次真机 USB 服务导入成功；仓库尚未归档该次会话 manifest、画面照片或逐项功能验收。跨重启恢复和 WBI/暖启动行为仍未验收。

关键证据在 `ramfx/evidence/`，静态 setter 分析见 [R3 原厂 setter 证据](evidence/r3-static-setters.md)。

## IMLOG 采集

`navdriver.py` 支持 `IMLOG` 队列命令，用于经串口读取 guest `/tmp/im.log` 中的 `FX30_RAMFX` 行。等待 `NAVLOOP_START` 并在帧中确认 RAMFX 高亮后，对同一个 run 显式执行：

```bash
bash ramfx/menu-back-probe.sh "$RUN"
bash ramfx/menu-back-collect.sh "$RUN"
```

脚本不向异常监视器发送 shell 命令。`PROBE_DONE` 只表示采集完成，不代表菜单行为已经验收。

## 技术文档

- [菜单移植笔记](menu-investigation.md)：FX30 菜单结构、键路由、setter 和当前边界。
- [验收方案](test-plan.md)：对照、复验和放行标准。

## 色彩状态

`python3 ramfx/fx30_lmat.py /path/to/cpapp-b.bin` 只读检查 FX30 Lmat / Chroma 注册表。已知 Lmat 表区 `0x013298c8`、长度 `0x7000`，但 Creative Look 活动槽及刷新时机仍未确认。当前 guest 不写 CP。

主机侧测试：

```bash
gcc -std=c11 -Wall -Wextra -Werror '-DFX30_LOOK_PROFILE="test-look-profile.h"' \
    ramfx/test-ramfx.c -o /tmp/fx30-test-ramfx
/tmp/fx30-test-ramfx
```


