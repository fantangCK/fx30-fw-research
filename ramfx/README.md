# FX30 RAMFX

RAMFX 是独立的 FX30 6.01 QEMU 运行时菜单实验：借鉴 Wildcard 的原生菜单思路，不依赖外部模块框架或固件补丁。菜单安装和 hook 只存在于进程内存；RAW/Burst 功能项调用原厂 setter，因此设置本身按原厂路径处理，不能简单等同为“拔电即恢复”。

它不是真机部署方案，不直接写固件、PDT/BK4 或 SD 配置。

**与 pilot 的边界**：ramfx 不加载、不构建、不维护 `pilot/` 模块；OG/超采和
Pilot 框架菜单归 `pilot/`。pilot 文件只可作为外部证据参考，除非用户明确要求
pilot 线，ramfx 工作成果不得写入 `pilot/`。`ramfx/start.sh` 会主动移除测试
rootfs 中可能残留的 pilot framework artifact，这是隔离措施，不是对 pilot 的依赖。

## 目录结构（ramfx 模块化）

```
ramfx/
  modules/
    menu/         native-menu.c      RAMFX 原生菜单（RAW/Burst/Looks 两级 pseudo 嵌套）
    rawgate/      wildcard-fx30.c    终端 RAW 门控实验件（默认构建目标）
                  test-ramfx.c       宿主侧 mock 测试，仅 PC，禁止上机
    cpprobe/      cp-probe.c         CP DMA 只读探针（CL-2 验证，QEMU 已结案：sen_dma 不通）
    layoutprobe/  probe-menu.c       QEMU-only 菜单布局探针
  tools/          宿主侧分析脚本（内存扫描/gamma 桥梁/矩阵验证/菜单调查）
  evidence/       扫描样本、imlog、帧截图、侦察文档
  build-ramfx.sh  交叉编译（GLIBC ≤2.17 红线）
  start.sh        QEMU 实验启动器
```

每个模块目录带 `module.json` 描述，`camera` 标记真机资格：
仅 `menu` 为 true；`rawgate`（实验）、`cpprobe`/`layoutprobe`（QEMU 探针）永不进入真机构建。

## 真机构建

```bash
bash ramfx/build-camera.sh CAMERA_LIB_ROOT OUTPUT_DIR
```

只编译 `camera: true` 的模块，产物按模块命名（`ramfx-menu.so`），
soname 同步区分，避免与 QEMU 探针构建混淆。构建内嵌硬门：
引用 GLIBC_2.18+ 符号的产物直接删除并失败（真机 glibc 2.25）。
模块是互斥的 LD_PRELOAD 载荷变体，
构建时由 `--layout-probe/--entry-preview/--native-menu/--cp-probe` 选择，
产物统一为 `ramfx.so`（soname 相同，一次实验只装一个）。

## 运行

新开 QEMU 实验前按仓库约定先完整重启 WSL。进入 Ubuntu，以 root 在仓库根目录运行：

```bash
bash ramfx/start.sh                  # 默认 = 纯原厂（stock-control），首次向导选择 English
bash ramfx/start.sh --prepare-only   # 只打包，不启动
bash ramfx/start.sh --runtime        # 旧的终端 RAW 门控实验
bash ramfx/start.sh --entry-preview  # 只验证入口可见
bash ramfx/start.sh --native-menu    # 测试 RAMFX 原生菜单
```

默认使用 stock-control 并通过首次向导选择 English。使用 --no-bootseq 可手动设置语言；
相机落在出厂首次向导属正常（Backup 不持久，见 RAMFX-HANDOFF.md §2）。
会话交接与新 AI 开场提示词：[RAMFX-HANDOFF.md](RAMFX-HANDOFF.md)。

已有 QEMU 正在运行时，启动模式会拒绝执行。测试 initrd 使用经 SHA-256 校验的原厂 `appFw.so` 和 CP 镜像；不会修改已有测试卡、guest root 或 `ui.cpio`。guest `/proc` 线程扫描默认关闭；只有明确诊断需要时才加 `--thread-probe`（旧拼写 `--no-thread-probe` 仍接受但已是默认行为）。

## 恢复菜单现场

在 WSL 重启后运行 `bash ramfx/start.sh --restore-menu --web`，从
`/root/ramfx-build/menu-checkpoint` 恢复。也可用 `--restore <checkpoint目录>`
指定另一份快照。保存时在所需画面向 `/tmp/navq/` 投递内容为 `RAMFX_SAVE` 的队列文件。
导航器在本次运行目录创建 `checkpoint/`，日志出现 `RAMFX_SAVED` 表示写完。
在首次配置的机器上，用 `ln -s /完整运行目录/checkpoint /root/ramfx-build/menu-checkpoint` 将已验证的快照设为默认入口。
保留 `initrd.path` 指向的原始 initrd；恢复时会校验内核、initrd、设备树和 QEMU，并恢复四个索尼硬件定时器。
快照保存当时运行的模块，修改菜单代码后需要冷启动并重新保存。

## 原生菜单行为

- `--entry-preview` 只发布 `44/56 操作カスタマイズ` 中的 RAMFX 行，不注册子菜单；不要在该行按 Enter。
- `--native-menu` 注册 `RAMFX` 子菜单（两级 pseudo-三级：分类页→行页）。上下键选择，ENTER 调用原厂 setter；读回成功后返回父页。MENU 或 LEFT 逐级返回（叶级→分类页，分类页→关列表），不写设置。`*` 表示当前值。产物名 `ramfx.so`。
- Video Modes 的 OG 项使用 XAVC S 4K；NTSC 为 23.98p，PAL 为 25p。选中后进入 OG Recording Quality，可选 60M 或 100M 4:2:0，4:2:2 为 NTSC 100M、PAL 140M。星号来自当前设置的读回值。Proxy 开启、S&Q 或未知区域会拒绝启用。Stock 解除 OG 录制设置限制。此模块控制 AP 菜单和设置，OG 的传感器与编码器模式仍需相应引擎。
- RAW 提供 `Lossless`、`Compressed`、`Uncompressed`；只改主槽 `0x387`，不切换 File Format，双槽上下文不写。
- Burst 提供 `Hi+`、`Hi`、`Mid`、`Lo` 和 `Drive: Single`；只在静态照片模式提交，Drive 仅在 Single/Continuous 间切换。
- 原厂 setter 可以按正常路径持久化。测试后应把 RAW/Burst 改回进入前的值；进程重启只能移除 RAMFX 菜单和 hook，不能作为设置回滚手段。

## 当前验证状态

QEMU 已验证：

- RAMFX 入口、子页、返回和重进。
- RAW getter/setter 读回链：`5 → 1 → 0 → 5`。
- Burst 部分档位读回链：Hi+ `0/0 → 1/0`、Hi `1/0 → 1/1`，以及一轮 `0/0 → 1/3 → 0/3`。
- `IMLOG` 串口提取链和按键两边沿回执。

未验证或未通过：

- Mid 档位在一次提交前遇到已知 QEMU 基线 `mm/slab.c:2984`，不能计为通过。
- QEMU 无 CMOS，不能验证 ARW 编码、位深、连拍帧率、缓冲或写卡影响。
- `0x1100` 是否由后续通知/规则引擎联动仍未动态确认。
- 真机兼容性、跨重启持久化和恢复流程未验收。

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
