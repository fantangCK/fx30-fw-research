# AGENTS.md — FX30 固件逆向与 QEMU 模拟项目

索尼 ILME-FX30 6.01 固件逆向工程：菜单解锁补丁（RAW 文件类型/连拍速度）、
QEMU 全系统模拟验证、真机部署工具链。

## 仓库结构速查

```
tools/                    # Windows 侧固件分析/补丁工具（纯 Python 提取链、PDT 工具）
  fx30_tool.py, pdt_*.py  # 真机 PDT 读写工具
docs/                     # 精简后的使用指南与稳定结论
qemu/                     # QEMU 模拟器区（大产物已 gitignore）
  kit/                    # ★ 可发布的增强套件（overlay + 交互工具 + install.sh）
  fx30-start.bat          # Windows 一键启动
  workspace/              # 本地工作区（不入库）
dumps/                    # 固件 dump（不入库）
```

上游基础：[chocotan/fx30-qemu](https://github.com/chocotan/fx30-qemu)（MIT），
本仓库的 QEMU 工作是对它的增强（RAW 补丁、交互导航、速度优化、组合补丁）。

## ramfx / pilot 分离纪律（2026-12-12 用户明确要求）

- `ramfx/`：QEMU 原生运行时菜单实验 + CL（Creative Look）滤镜线。
- `pilot/`：Pilot 框架适配、OG/超采和 Pilot 模块实现；OG 专属 host 工具在 `pilot/tools/`。
- 两边不共享构建入口，不把对方源码当实现依赖；交叉引用只允许作为已冻结证据。
- ramfx 会话除非用户明确要求切到 pilot 线，不得修改/构建/验证 `pilot/`；反之亦然。
- `ramfx/start.sh` 删除测试 rootfs 中可能残留的 pilot framework artifact 是隔离措施，不是依赖。

例外已发生（2026-12 用户明确要求的一次性单向移植）：ramfx 正式版功能已全量移植进
pilot 模块——looks=完整 CL 引擎（cl-data.h 字节一致）、adc14=事务+selector、stills=RAW↔ADC14
联动、opengate 合并机内回放修复（pb_data/pb_exact 字节一致+pilot_playback.c，进 OG 末尾配对、
离 OG 先拆）。recording 未独立移植（opengate/recording.inc 已有等价实现）。未移植：5.7K OG、
HS AP、传感器诊断、LOOK_TONE、QEMU 回放实验件。对应关系见 pilot/docs-ramfx-sync.md。
该移植不反转分离纪律：此后 ramfx/pilot 仍各自独立演进，不回链维护。


## FX30 新功能开发流程（RAMFX）

1. **定基线和验收条件。** 先查 `docs/13-tested-content-index.md`、`docs/14-version-validation.md` 和对应专题的最新实测记录。记下机型、固件、Git 提交、未提交改动、模式/制式及 stock 对照。写清要改变的行为、可观察指标、禁止写入的状态和恢复方法。历史实验不是当前支持清单。
2. **先只读，找状态归属。** 从原厂菜单动作追到 getter/setter、模式门控和实际消费者，区分 AP 显示、原生设置/PDT、av-cam 和 CP。一次只改一个条件，比较 stock → 切换 → 还原的读回。优先复用原厂接口；只有表项、字符串或其他机型地址时停在取证阶段，不猜写。同步按下节评估重启恢复。
3. **先写失败用例，再做最小改动。** 在 `ramfx/tests/` 用 host fixture 覆盖 stock、已达目标、模式不符、未知/混合值、读写失败和重复操作。写前核对版本及完整前像，保存原值；写后逐项读回，失败回滚并验证。回滚不完整时停止自动写入，提示人工恢复。
4. **接入正式源码。** 先查 `ramfx/modules/README.md` 和现有实现。功能放对应子目录，共享声明用 `ramfx/modules/features.h`；菜单数据、动作、显示分别看 `menu-layout.h`、`menu-actions.c`、`menu-render.c`。以 `build-camera.sh` 实际编译列表为准，不在旧单文件 `native-menu.c` 同步开发。诊断代码与生产路径分开，不复制整套源码或构建脚本做版本分支。
5. **分层验证，不跨层推断。** 先跑相关 host 测试；菜单变化按 `docs/5-qemu.md` 做 stock/RAMFX 冷启动对照，确认加载的是新模块，测进入、选择、取消、返回、Reset 和读回。恢复旧快照不能证明新构建生效。真机按下文部署红线先只读、再受控写入、最后还原；逐项记录返回值、读回和实际输出。例：`docs/7-adc14-mode-trace.md` 的 A000 读回证明模式选择，最终位深仍需成对 ARW 样片；视频按 `ramfx/docs/og-os-support-matrix.md` 核对制式、录制和回放。
6. **构建与交接。** 按 `docs/12-ramfx-maintenance.md` 在 WSL ext4 用 `bash ramfx/build-camera.sh CAMERA_LIB_ROOT OUTPUT_DIR` 编译，交付分片用 `bash ramfx/build-package.sh CAMERA_LIB_ROOT OUTPUT_DIR`，诊断包显式加 `--diagnostics`。核对 AArch64、GLIBC 上限和 SHA-256。更新专题文档及验收索引，列明测试条件、证据位置、失败/未测项和恢复步骤；私有快照、固件与临时产物不入库。

## RAMFX watchdog 设计纪律（2026-12-25 用户明确要求）

做 ramfx 新项目或新功能时必须同步评估电源键 suspend/resume、WBI 暖启动与拔电池冷启动后的状态：

- AP 原生设置/PDT 状态与 CP/av-cam RAM patch 要分开分析；只有 RAM-only 效果才需要 watchdog。
- 适合 watchdog 的功能必须同时满足：目标状态明确、重放幂等、先 live probe、foreign/mixed 状态拒绝写、写入时机安全或有严格门控。
- 不允许把多阶段 pipeline 事务（OG/HD OS/playback 类）做成盲目后台重放；这类功能优先显式 Reset/recovery。
- 目标状态不能只依赖易失 static 变量，除非已明确只覆盖 AP 内存保留的 suspend/resume 场景；否则需要原生设置、PDT 或其他持久来源。
- 新 watchdog 必须有 host fixture/静态验证、并发保护、失败退避，并在 release notes 标明哪些场景仍需真机验收。

## WSL /root 布局（2026-12-12 整理后）

```
/root/fx30/         QEMU 运行时（fx30-qemu 仓库副本 + runtime/analysis，勿动）
/root/qemu/kit/     交互工具权威版（keypad.py/navdriver.py/install.sh）
/root/ramfx-src/    RAMFX 模块源码（非 git，唯一副本，勿删）+ start.sh 现役流程
/root/ramfx-build/  RAMFX 编译输出（可重建）
/root/bin/          legacy 快速启动器 fx30-start*.sh
/root/scripts/      一次性实验脚本存档（含 README；多数硬编码已失效路径）
/root/archive/      历史实验归档
/root/upstream/     Pilot-fx30 git clone（giggity-flip/Pilot-fx30）
```
已删除：pilot-build(17G)、build(629M)、images/logs/frames/cp-scan/ogscan-ref/reports/sync
——全部可重建或纯实验碎片。编译产物勿再堆放 /root 顶层。

## 关键工作流（agent 复现用）

### 构建/部署（完整流程见 docs/5-qemu.md）

```bash
# WSL2 Ubuntu 内，以 root：
# 1. 编译 QEMU 11.1.2 + 三个索尼补丁（qemu/build-qemu-wsl2.sh 参考）
# 2. 固件导入（必须在 WSL 原生文件系统！）
cd /root/fx30/fx30-qemu/runtime/analysis && python3 fx30_import.py
# 3. 安装本仓库 kit
bash /path/to/qemu/kit/install.sh /root/fx30/fx30-qemu
# 4. guest 注入件 + 打包
bash tools/build-ui.sh && FX30_RAW_MENU=1 python3 tools/stage-ui.py
# 5. 启动（默认浏览器界面；Windows 也可用 qemu/fx30-start.bat）
bash qemu/start.sh --web
```

### 验证命令

- boot 成功标志：console.log 出现 `FX30_GUEST_READY` → `FULL_SOUND_OWNER_READY` → `FX30_SESSION_APP_STARTED`
- 帧验证：`menu-runs/<run>/frame-*.ppm` → `python3 ../../ppm2png.py .` 转 PNG 查看
- 探针：keypad 按 `p` → `cat /root/probe.txt`（产品列=7/模式证据/线程状态）

### 补丁工作流

RAW 菜单固化补丁已退役（2026-12-28）：仓库级 `tools/patch_appfw_rawmenu.py` 删除，
QEMU kit 自留副本 `qemu/kit/overlay/tools/patch-appfw-rawmenu.py` 仅供模拟。
真机 RAW 文件类型/ADC14 由 RAMFX/Pilot 承担。连拍菜单离线补丁器仍在
`tools/firmware_menu_patch.py`（只读写本地 appFw.so 副本）。

## 血泪教训（别再踩）

0. **每次启动 QEMU 实验前完整重启 WSL**：Windows PowerShell 执行
   `wsl --shutdown`，等 10 秒再重开 Ubuntu。隔夜/多次实验后的 WSL 必然
   积累 D-state 僵尸、/proc 抖动、WSLg 衰竭——不重启就是拿实验周期喂bug。
   2026-12-09 一天塌 6 次的教训。用户明确要求。


1. **权限/符号链接**：固件解包/打包必须在 WSL 原生 ext4 里做。Windows 或 /mnt/x 会丢执行位、符号链接变复制 → `Failed to execute /init (error -13)` 内核恐慌
2. **.interp 陷阱**：Windows MSYS2 交叉编译的 aarch64 二进制 ELF 解释器嵌入 `E:/...` 路径，guest 里 `not found`。必须在 WSL 里跑 `build-ui.sh`
3. **CRLF**：Windows 检出的 `.sh`/`.py` 带 CRLF，`set: pipefail: invalid option` 这类错就是它。全部 `sed -i 's/\r$//'`
4. **声效内存保留**：cmdline 必须带 `memrsv=0x00020000@0x41d000000:uc fullsystem.sound-owner=1`（见 run-ui.py 的 EXTRA），否则 `FULL_SOUND_OWNER_FAILED` 且 session.sh exit 1，AP 永远不起
5. **stale FAT**：`ui-card.fat` 全零残次文件会让 mkfs 跳过、fsck 报 `Logical sector size is zero`——删掉重跑
6. **smp=1**：`smp=4` MTTCG 同步开销拖垮串口往返，输入超时。一次只改一个变量
7. **注入白名单**：`fx30-input.c key_mask()` 硬编码只放行 nav 六键+0x7095+门控项，任意键码扫描前必须先修这个，否则试验注定失败
8. **像素映射对话框**：取消键默认高亮，直接回车；先按方向键会选中 OK，无传感器像素映射永远卡死，只能重启
9. **pkill 自杀**：`pkill -f navdriver` 会匹配自己命令行。用 `pkill -f 'navdriv[e]r'` 且同一命令行里不得出现裸字样
10. **wsl 变量展开**：`wsl bash -c "...$VAR..."` 嵌套层会提前展开/吞掉变量——脚本里写全路径，或用 `<<'EOF'` 单引号 heredoc
11. **守护化**：WSL 会话回收会连坐杀进程——`setsid nohup ... </dev/null` 完全脱离
12. **会话外拷文件**：`/mnt/e/...` 偶发静默失败，拷贝后必须 `ls` 验证

## QEMU 运行架构要点

- 交互链：浏览器按键/触控 → `web_console.py` → navdriver.py → 串口 shell 写 `/tmp/fx30-key.request` 或 `/tmp/fx30-touch.request` → guest fx30-input 注入原厂回调；keypad.py 仍可按原路径写 `/tmp/navq/` 队列文件（纳秒时间戳命名）
- 所有 QEMU 启动默认使用 Web（`-display none`，默认端口 8765），不使用 WSLg/GTK。启动后核对实际进程参数和 Web 服务，不能只看启动脚本提示。操控只走注入链。
- `-m 24576` 是覆盖固定高位物理地址布局的虚拟内存尺寸，不是宿主常驻需求；2026-12-10 实测启动后 RSS 约 4.35GB。`.wslconfig` 建议 `memory=16GB`，不要再按 27GB 放大宿主压力
- 速度优化已应用：loglevel=3、去 initcall_debug、tb-size=1024（在 overlay 的 fx30_qemu.py）

## 未完成事项（接手先看）

1. 动态订阅表（fx30-input.c SetEventKeyList 钩子记录真实键表）→ MODE 等任意键可用
2. `Backup_sync_all` 持久化链路（参数/语言跨重启保存）
3. vpool_alloc 渲染停顿根治（上游未解）
4. 节能黑屏后的唤醒/恢复显示路径仍未完全建模
5. OG+Proxy 1920×1280：四阶段取证计划见 ramfx/docs/ramfx-history.md 末节。
   QEMU 无 CP 执行能力，CP 侧取证必须真机；阶段 0 离线枚举 av-cam proxy profile 先行。
   未取证前不写任何猜测性补丁（entry11/13 实验已证伪该路线）

**QEMU 空闲黑屏已破案（2026-12-11）**：默认 `パワーセーブ 開始時間=5分` 触发原厂节能流程；
黑屏时间与该计时一致，菜单设为 `切` 后超过原黑屏窗口仍亮屏。黑屏动作表现为
`grm::CmdFillrect::stage1()` 全幅黑填充；不是 GPE flush 丢失、RAMFB 故障或 slab 崩溃。
长运行实验用 `ramfx/start.sh --power-save-off`（bootseq 自动走菜单设为 `切` 并确认）。
该设置不持久、不补丁固件。

~~RAW 菜单~~ **已退役（2026-12-28）**：v2 三槽 15 字节补丁曾在 QEMU 验证
菜单行出现/三选项齐全/无损压缩可选中（见 `docs/6-raw-menu-patch.md`，
三槽状态互斥：状态=3 → 0x38d/0x393 组，≠3 → 0x387 组）。因单独固化路径
不含 ADC14 联动、无法提供 14-bit RAW，仓库级补丁器与 fx30.py 的 PDT RAW
写入/内存 14bit/ADC14 实验入口已全部移除；RAW+ADC14 统一由 RAMFX/Pilot
模块实现。QEMU kit 的模拟副本保留。

PDT 稳定结论见 `docs/3-pdt.md`；完整部署见 `docs/5-qemu.md`

## 真机部署红线

任何固件修改后上真机前**必须清理 WBI**（Warm Boot Image），否则相机从旧快照恢复
等于没改。流程见上游 report/2026-11-04-fx30-device-burst/。QEMU 验证≠出片验证：
无 CMOS 不能真拍，RAW 实际编码只能真机验收。

Pilot AP 写入必须走 `fx30.py`/`pilot/pilot_flash.py` wrapper，不要绕过它直接调用
上游 flash 工具：wrapper 会在 `ap-prepare` 后重构四窗口外 appFw baseline，检测
RAMFX RAW/Burst 持久补丁、未知非窗口修改、已有 Pilot 和重复 install；foreign/unknown
状态默认拒绝 AP install/update，但保留 restore/recovery 路径。手工上游命令没有这层防护。

## pilotmod 血泪教训（2026-12-09 破案）

- **GLIBC 版本陷阱**：WSL 编译的 aarch64 .so 若引用 GLIBC_2.34+ 符号
  （pthread_create/dlopen/dlsym 在 2.34 并入了 libc），相机 glibc 2.25 的
  动态链接器直接拒绝加载，进程开场即死无任何输出。验证方法：
  `objdump -T x.so | grep -o 'GLIBC_2\.[0-9]*' | sort -Vu | tail -1` 必须 ≤2.17
- 修复：`.symver` 强制绑老版本（见 pilotmod-preload.c）
- **appFw.so 不是 im.elf 的 NEEDED 依赖**，是运行时 dlopen 的——
  构造函数同步补丁注定失败，必须延迟机制（线程轮询或 dlopen 拦截）
- guest shell 是裁剪 busybox：**没有 wc/tail**，探针脚本只用 cat/grep/ls/echo
- im.elf 的输出（含 preload 库 stderr）在 **/tmp/im.log**，不在 console.log

## 环境稳定性教训（2026-12-09 第二轮）

- **D-state 僵尸**：QEMU 大内存进程在内存压力下会进入不可杀状态
  （kill -9 无效，/proc/pid/maps 读空）——WSL2 痼疾，唯一解法是
  预防：单实例纪律 + 启动前确认内存充足 + 内存压力大时先杀旧实例
- **24GB 实例 + WSL 自身开销逼近宿主极限时 WSLg 必先崩**——
  实验验证不依赖显示：帧 ppm + console.log + 内存扫描三件套足够，
  GTK 窗口只是用户体验层
- 后台启动连锁失败排查顺序：cpio格式(必须plain newc,禁gzip) →
  navdriver孤儿(会偷吃navq) → D-state残留 → 内存余量

## mm/slab.c:2984 长运行崩溃——**已解决（2026-12-11）**

- 现象不是 qemu-system 宿主进程崩溃/WSL OOM，而是 guest 内核触发
  `BUG_ON(page->active >= cachep->num)`。含义：slab partial/free 链表中
  出现无对象 slab，通常是 double-free/越界写等内核内存破坏的事后爆点。
- oops 的 `Comm` 是命中断言时的当前任务，不足以定位根因：已见
  `uipc_dumper`、`get_finger_prin`、`AppFw`。stock 对照也崩，RAMFX 不
  是复现的必要条件。（首次破坏来源当时未定位，次日已破案，见末节。）
- `get_finger_print.sh` 打 stub 只能改变触发时序，不能根治；`memrsv` 额外资源区
  已确认被内核解析，ramfb 重叠 allocator 目前无证据。
- guest 可用内存小（5GiB DDR 约 4GiB memrsv，MemTotal 约 1.9GiB）；
  observer 无界写 `/tmp/menu-load.log` 和 `/dev/console` 会放大压力。
- 不要把内核日志时间戳当宿主时间或真实相机时间。`stability.jsonl`
  的 `guest_clock` 只是最后一个匹配到的日志时间戳。
  `icount sleep=off` 仍可跳到下一定时器截止点，也仍复现 slab BUG。
- 模块 A/B 必须检查实际加载链（包含 `/simulation/session.sh`）和
  guest `/proc/modules`。之前的 `ioexp` 实验没有使模块真正缺席。
- RAMFX `start.sh` 默认关闭 thread probe；只有显式 `--thread-probe` 才枚举
  guest `/proc/<pid>/task`/`maps`。
- 2026-12-11 有界 watchpoint 实锤：`active 6→7` 的首次异常写入来自
  `stream2` mmap → `vm_insert_page`/`get_page` 的 guest CPU refcount 原子加一，
  不是 free_block 首次写坏，也不是设备模型静默写。
- 2026-12-11 根因修复（纯板级，已验证）：initrd 原先加载到 `0x440000000`，
  正压在大型 `memrsv ... :uc` 保留区/stream2 缓冲区内；`free_initrd_mem`
  把这些页退回 buddy 时覆盖 memrsv 保留 → slab 与 stream2 双重所有权。
  修复：`fx30_qemu.py` `INITRD_ADDR=0x500100000`（挪进板子额外声明的内存）、
  `DDR_BYTES=0x200000000`（8GiB——initrd 不再"免费"后 boot 解包峰值 ~1.7GB，
  5GiB 会在 unpack_to_rootfs 里 OOM）。stock 对照从 26 秒必崩变为 492 秒+
  零异常（含 27 键菜单压力）。**改 QEMU 内存/initrd 布局前必须先读
  docs/5-qemu.md 的 slab 取证记录**；不能外推实机有同病。

## pilot 提取管线血泪教训（2026-12-09 第三轮）

- **SHX 协议格式**：navq 投送的 shell 命令必须是 `SHX:` + hex(命令字符串)，
  裸文本会被 navdriver 静默忽略（文件被消费但零执行）
- **SHX 传输中 `$变量` 会被吃掉**——禁止 shell 循环变量，全部手动展开；
  反引号命令替换也会返回空——用 pidof 等单行命令直接输出
- **SHX/vm.run 长命令会被串口行输入截断**（2026-12-11 实测约 1KiB 量级）：
  截断后末尾完成标记丢失，navdriver 只会等成 `SHX_TIMEOUT no completion marker`，
  这不是 guest 卡死。批量取证必须拆成多条短命令，或先写入 guest 脚本再执行。
- **guest→host 二进制提取管线**（替代内存扫描，快且结果无歧义）：
  `dd if=/image_mmca bs=512 skip=X count=N | gzip` → 串口 → host 侧 ONLCR 逆转
  → FAT32 python 解析。tty ONLCR 把 `\n`→`\r\n` 腐蚀二进制，但变换可逆
  （`\r` 后紧跟 `\n` 则删 `\r`，gzip CRC 可验证）。工具 qemu/kit/overlay/tools/extract-mmca.py
- **关键提速**：第一次抓 FAT 表后任何文件可算精确 dd skip/count 窗口，
  100KB 原始数据 gzip 后 <1KB
- **busybox 有**: dd cat ls echo printf gzip pidof；
  **没有**: head tail wc strings od hexdump base64 stty uuencode
- **卡镜像簇大小必须用 32KB**（`mkfs.vfat -F 32 -s 64`）：默认 512 字节簇
  产生 26 万簇，相机 GetFreeSpace 扫 FAT 巨慢，数据库初始化死循环卡死
  （"管理ファイル準備中" 进度条满但过不去）。真 SD 卡标准就是 32KB 簇

## Pilot local 工作区强制规范

以下长期约束适用于以后所有 AI 对话、自动化任务和脚本，不改变上面的分线和真机纪律。详见 [工作区维护说明](pilot/docs/local-workspace.md)。

- `pilot/local/` 是 Git 忽略的受管理私有工作区。根目录只允许 `firmware`、`analysis`、`modules`、`build`、`device`、`evidence`、`logs`、`tools`、`archive`、`temp`、`README.md` 和明确批准的管理文件。不得随手创建其他根目录或文件，不得用快捷方式、符号链接、Junction 或隐藏属性规避规范。
- 创建前先检查同类数据、目录和正在使用它们的进程及会话；复用模块，不按对话复制工作区。新增永久目录与自有文件使用简短英文小写 snake_case，不用随机后缀、无意义时间戳、中文名或散落的二进制和压缩包。原厂、系统、第三方和协议内部命名按原样保留。
- 正式源码只维护在 `pilot/modules/`、`pilot/tools/`。原厂与机身固件分放 `firmware/{stock,device}/fx30_601/`，索引进 `analysis/{ap,cp}/fx30_601/`；模块实验进 `modules/<module>/results/<topic>/run_NNN/`，构建进 `build/`，日志进 `logs/<category>/`，备份与部署进 `device/{backups,deployment}/<module>/vX_Y_Z/run_NNN/`（数字版本，如 `v0_5_7`）。
- 新 Python 工具必须使用 `pilot/tools/local_paths.py`。在仓库根用 `python -B pilot/tools/local_paths.py modules precapture results exposure --run` 原子分配；换模块名和主题即可。并行任务不得共用可写结果，不覆盖历史记录。随机工作目录只放 `temp/`，任务结束清理自己创建的临时产物。
- 不得删除、移动、覆盖其他活动对话使用的数据；有冲突先登记 `archive/migration/pending_migrations.json`。不得擅改设备备份、原始校准、状态和刷机恢复材料。迁移前后核对 SHA-256，清理前列清单并核对来源；回收站不是备份。
- 所有新增输出路径须通过 `python -B pilot/tools/check_local_layout.py --strict`；不得要求干净检出有私有数据。任务结束须汇报新增文件的用途、路径、验证及未完成项。

## Pilot 唯一开发入口

`pilot/` 是 `fantangCK/Pilot` 的子模块。只在 `fx30-targets` 开发；`main` 保持官方镜像。初始化：`git submodule update --init pilot`，开发前检查 `git -C pilot status -sb`，确认工作区和主仓指针后再切 `fx30-targets`。新检出可在子模块添加 `upstream` 指向 `https://github.com/Himpq/Pilot.git`。

不再维护独立 Pilot 克隆或嵌套 upstream。复用子模块自身 `sdk/`、`patch/`、`modules/`、`tools/`，遵守 `pilot/AGENTS.md` 和前述私有数据纪律。先提交并推送子模块，验证远端提交存在后再更新主仓 Gitlink。历史记录里的旧 SDK 位置不作为现役依赖。安装保护见 `docs/15-install-integrity.md`。
