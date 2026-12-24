# QEMU 部署与操作

在 Windows + WSL2 中运行索尼 ILME-FX30 6.01 官方固件。Windows 启动脚本会打开本机浏览器，显示原厂 LCD，并提供按键、截图和串口日志。

固件文件是索尼版权物，本仓库不提供。需要合法持有 FX30 6.01 官方更新包并自行提取。上游模拟器基础是 [chocotan/fx30-qemu](https://github.com/chocotan/fx30-qemu)（MIT）。

## 架构

```text
Windows 浏览器 ← localhost ← WSL2 网页服务 ← QMP screendump ← qemu-system-aarch64
                                  ├─ FX30 官方内核
                                  ├─ bootin.elf → im.elf → appFw.so
                                  └─ 原厂菜单系统

网页按键 → navdriver.py → 串口 shell → guest fx30-input → 原厂输入回调
keypad.py → /tmp/navq ↗
```

网页按键映射到 FX30 已有的实体键回调。LCD 支持实时刷新和截图。

## 环境要求

- WSL2 Ubuntu 24.04。
- QEMU 命令行保留 `-m 24576`：这是为了覆盖索尼固件固定的高位物理地址布局，不代表宿主会实际常驻 24GB。2026-12-10 短时实测：QEMU `VmSize` 约 28GB，但启动后 `VmRSS` 仅约 4.35GB。
- `C:\Users\<你>\.wslconfig` 建议显式限制为 16GB；过大的 WSL 上限只会放大宿主内存压力，不能修复 guest 内核异常：

```ini
[wsl2]
memory=16GB
processors=8
```

- 每次启动新的 QEMU 实验前，在 Windows PowerShell 完整重启 WSL：

```powershell
wsl --shutdown
```

等待约 10 秒再打开 Ubuntu。隔夜或多次实验后的 WSL 可能积累 D-state 进程、`/proc` 抖动和 WSLg 衰竭。

## 编译 QEMU

在 WSL 内以 root 或 sudo 执行：

```bash
apt-get update && apt-get install -y build-essential ninja-build meson pkg-config \
  libglib2.0-dev libpixman-1-dev libgtk-3-dev libsdl2-dev libseccomp-dev \
  libfdt-dev python3 python3-venv clang lld dosfstools cpio gcc-aarch64-linux-gnu \
  zlib1g-dev libslirp0 git

git clone https://github.com/chocotan/fx30-qemu /root/fx30/fx30-qemu
```

下载 QEMU 11.1.2，应用上游三个索尼补丁，再编译 `aarch64-softmmu`。参考脚本：

```bash
qemu/build-qemu-wsl2.sh
```

产物按上游约定放在：

```text
/root/fx30/fx30-qemu/runtime/sources/qemu-11.1.2/build-sony-ui/qemu-system-aarch64
```

## 固件导入

准备索尼官方 ILME-FX30 6.01 更新包 `BODYDATA.DAT`：

```text
SHA256 33f287f322990b20796cafcd968d130fac04228f5b620b823f407b09a02428f9
```

把文件放到上游克隆约定的 firmware 目录后，在 **WSL 原生文件系统**执行：

```bash
cd /root/fx30/fx30-qemu/runtime/analysis
python3 fx30_import.py --bodydata ../../firmware/BODYDATA.DAT
```

成功标志类似：

```text
FX30_PREPARED ... files=4349
```

不要在 `/mnt/c`、`/mnt/e` 或 Windows 文件系统里解包/打包固件。权限位和符号链接会损坏，典型结果是 `Failed to execute /init (error -13)` 内核恐慌。

## 安装增强 kit

在 WSL 内：

```bash
bash /mnt/e/ProgramProject/Builder/fx30-fw-search/qemu/kit/install.sh /root/fx30/fx30-qemu
```

kit 主要内容：

| 文件 | 作用 |
|---|---|
| `overlay/tools/patch-appfw-rawmenu.py` | RAW 菜单 v2 补丁器，三槽 15 字节 |
| `overlay/tools/stage-ui.py` | 打包器，支持 `FX30_RAW_MENU` / `FX30_APPFW_BURST` |
| `overlay/tools/run-ui.py` | 验收器 |
| `overlay/runtime/analysis/fx30_qemu.py` | 速度优化版 QEMU 配置 |
| `navdriver.py` | 队列式按键导航和帧转储 |
| `keypad.py` | 终端键盘映射 |
| `fx30-start*.sh` | 启动脚本 |
| `ppm2png.py` | PPM 转 PNG |
| `web_console.py` / `astra_web_ui.html` | 浏览器 LCD、按键、触控和串口日志 |
| `fx30-web.sh` | 基线镜像简易浏览器入口 |

## 编译 guest 件并打包

```bash
cd /root/fx30/fx30-qemu
bash tools/build-ui.sh

# 基线
python3 tools/stage-ui.py

# RAW 菜单补丁
FX30_RAW_MENU=1 python3 tools/stage-ui.py

# 连拍菜单补丁
FX30_APPFW_BURST=1 python3 tools/stage-ui.py

# 组合；字节不重叠
FX30_APPFW_BURST=1 FX30_RAW_MENU=1 python3 tools/stage-ui.py
```

guest 件必须在 WSL 内编译。Windows/MSYS2 交叉产物可能把 `.interp` 写成 Windows 路径，guest 中表现为 `not found`。

若遇到 `Logical sector size is zero`，删除残次的 `runtime/analysis/simulation/ui-card.fat` 后重新打包。重建卡镜像时使用 32KB 簇（例如 `mkfs.vfat -F 32 -s 64`），否则相机扫 FAT 过慢，数据库初始化可能卡住。

## 启动和操控

完成 kit 安装和固件打包后，在 Windows 运行：

```text
qemu/fx30-start.bat
```

启动器按实验流程完整重启 WSL，等待 10 秒后在 `Ubuntu` 中启动无窗口 QEMU，并打开 [浏览器工作台](http://127.0.0.1:8765/)。发行版名可用 `FX30_WSL_DISTRO` 覆盖。可追加统一启动入口的模式和参数，例如：

```text
qemu/fx30-start.bat -ramfx
qemu/fx30-start.bat --port 9000 --settle 30
qemu/fx30-start.bat --power-save-off
```

WSL 中的同等入口是仓库统一启动脚本；`--web` 使用 `-display none` 并启动本地网页服务：

```bash
bash qemu/start.sh --web --open-browser   # 原厂对照
bash qemu/start.sh -ramfx --web           # RAMFX 原生菜单
bash qemu/start.sh --web --power-save-off # 长运行实验
```

也可在 kit 安装后运行 `/root/fx30-web.sh` 启动基线镜像的简易浏览器会话，再打开上述地址。该脚本不经过 `qemu/start.sh` 的 RAMFX/Pilot 模式编排。终端按 Ctrl+C 关闭会话。网页端提供 MENU、Fn、方向键、确认、截图和串口日志。实验性 LCD 触控支持点击和拖动，需重新安装 kit、运行 `tools/build-ui.sh` 并打包。页面显示「可点击或拖动 LCD」后即可发送触控，菜单响应以实际画面为准。

长时间运行可传入 `--power-save-off`，启动时按 [上游 PR #2](https://github.com/chocotan/fx30-qemu/pull/2) 的序列将节能设为关。序列依赖初始菜单布局。请在本次 `menu-runs/*` 的启动截图中确认设置值为 `切`。板级 initrd/memrsv 修复见 [上游 PR #1](https://github.com/chocotan/fx30-qemu/pull/1)。

2026-12-12 在 WSL2 Ubuntu 22.04、QEMU 11.1.2、FX30 6.01 基线镜像上，以 `/root/fx30-web.sh --settle 25` 验证。固件导入和打包使用 Python 3.12。网页 MENU 打开主菜单，点击 AWB 进入白平衡页，沿左侧列表从 (48, 343) 拖至 (48, 95) 滚到荧光灯预设，点取消返回主菜单，AWB 保持原值。浏览器缩放后的 LCD 点击也能打开 AWB。

GTK 与终端键盘模式仅保留为诊断路径，不再是默认显示方式；不传 `--web` 时可从 WSL 启动：

```bash
bash qemu/start.sh
sudo python3 /root/keypad.py
```

启动通常需要 3–5 分钟。`console.log` 的关键标志：

```text
FX30_GUEST_READY
FULL_SOUND_OWNER_READY
FX30_SESSION_APP_STARTED
```

首屏像素映射对话框中，“取消”默认高亮，直接按一次回车。不要先按方向键把高亮移动到 OK；无传感器像素映射会卡死。

keypad 常用键：

| 键 | 功能 |
|---|---|
| 方向键 / `waxe` | 菜单方向 |
| 回车 | ENTER |
| `m` | MENU |
| `f` | Fn |
| `h` / `s` | 半按 / 全按快门 |
| `d` | 截图 |
| `p` | 探针，输出 `/root/probe.txt` |
| `q` | 退出 keypad |

每键会自动转储 `menu-runs/<run>/frame-*.ppm`。转换 PNG：

```bash
python3 ../../ppm2png.py .
```

队列还支持 `DUMP` 和 `IMLOG` 特殊命令。`IMLOG` 经串口读取 guest `/tmp/im.log` 中的标记日志，要求收到完整定界后才写入 run 目录；异常监视器下不应继续发送 shell 命令。RAMFX 的采集封装见 `ramfx/menu-back-probe.sh` 和 `ramfx/menu-back-collect.sh`。

开机宏写在 `/root/bootseq.txt`，用逗号分隔：

```bash
echo 'ENTER,MENU,LEFT,DOWN,RIGHT' > /root/bootseq.txt
```

`ramfx/start.sh --power-save-off` 会把关闭电源节能所需的菜单导航追加到 bootseq：
进入 `设置 → 电源选项 → パワーセーブ 開始時間`，选择 `切` 并在确认框选择 `確認`。
这只是按正常菜单路径修改当前 guest 设置，不补丁固件；因 `Backup_save=0`，每次冷启动都要重新执行。RAMFX 整机快照可保留这项设置，见 [RAMFX 恢复菜单现场](../ramfx/README.md#恢复菜单现场)。

## 已知限制

- QEMU 无 CMOS，不能验证真实出片。
- 浏览器前台约每 100 ms 请求一帧；导航器约每 120 ms 采样一次，QEMU 画面有变化才重新编码。英文菜单冷启动通过上、确认、半按快门选择 English 并跳过配对。
- `smp>1` 已验证会拖慢串口往返，不要作为提速手段。
- 多轮菜单操作可能遇到上游未解的 `vpool_alloc` 渲染停顿。
- 索尼内核在 QEMU 下的 `mm/slab.c:2984` 崩溃已修复（initrd/memrsv 布局碰撞，2026-12-11）；若再出现 `Exception>`，先核对用的是否修复后的 `fx30_qemu.py`，不能直接归因于某个菜单补丁。
- `Backup_save=0` 时菜单设置不跨重启持久化。
- QEMU 下约 5 分钟空闲后的纯黑屏已确认是原厂 `パワーセーブ 開始時間` 流程，
  不是 GPE/RAMFB 绘制丢失或 guest 崩溃。证据是黑屏时间与默认 5 分钟设置一致，
  把该菜单项设为 `切` 后实例超过原黑屏窗口仍保持亮屏。黑屏动作本身表现为固件经
  `grm::CmdFillrect::stage1()` 做全幅黑色填充；flush 回执正常，之后不再重绘。
  已经进入节能黑屏后的注入按键不一定能唤醒显示，这条恢复路径仍未完全建模；
  长运行菜单实验应使用 `ramfx/start.sh --power-save-off`。
  设置 `FX30_DISPLAY_DEBUG=1` 可抓首张黑帧；另设 `FX30_DISPLAY_DEBUG_PIN_AP=1`
  可在亮帧采样时保留当时读取到的 AP 快照，供检查黑屏前后的位图 ID、更新类型及像素。

### `mm/slab.c:2984` 长运行崩溃——已解决（2026-12-11）

**根因**：initrd 原加载地址 `0x440000000` 落在大型保留区 `memrsv=0xCFC00000@0x430400000:uc`（也是 stream2 缓冲区范围）内。initramfs 解包后 `free_initrd_mem()` 把 initrd 占用页退回 buddy，**覆盖掉这些页上的 memrsv 保留**。buddy 把页分给 slab 的同时，stream2 的 mmap 路径按 `(phys,size)` 手工换算 `struct page *` 并调用 `vm_insert_page` 映射同一物理页——`get_page` 的 refcount+1 恰好落在 `struct page+0x18`，与 slab 的 active/inuse 偏移重叠，腐蚀 slab 计数后在后续分配中触发 `BUG_ON(page->active >= cachep->num)`。决定性证据：全部历史受害页 100% 落在 initrd 内存范围尾部窄窗口。

**修复**（纯 QEMU 板级侧，不改内核/固件、不屏蔽断言，`fx30_qemu.py`）：

- `INITRD_ADDR = 0x500100000`：挪进板子额外声明、不属任何 memrsv 的内存区，避开 `0x500000000` 处 8KiB pin-control 缓冲。
- `DDR_BYTES = 0x200000000`（8GiB）：initrd 不再重叠 memrsv 后，其约 746MB 在解包期间真实占用常规内存，boot 峰值约 1.7GB，5GiB 配置会在 `unpack_to_rootfs` OOM。QEMU 内存惰性分配，声明更大不耗宿主。

**验证**：修复前 stock 对照 26 秒即崩；修复后连续运行 492 秒以上，注入 27 个菜单按键，`kernel BUG`/`Exception`/`panic`/`OOM` 全部为零，历史受害页描述符 owner 全为 NULL。

**边界**：

1. 不外推到真机：已知真机 bootloader 把约 16 MB 的 initrd 放在 `0x408000000`，不涉及本次 QEMU 全量 rootfs initrd 的地址碰撞。
2. 不是 QEMU 设备模型写坏内存：命中写入明确是 guest CPU 在 `vm_insert_page` 路径的原子写。
3. 若再出现 `Exception>`，先核对使用的是否修复后的 `fx30_qemu.py`。

**取证方法要点**（适用于未来类似问题）：

- oops 里的 `Comm` 是踩到既有破坏的受害者，不是根因；本问题中 `uipc_dumper`、`AppFw` 等只是恰好分到了被双重占有的页。
- 长 run 的内核日志时间戳不等于宿主/真机时间；`icount sleep=off` 仍可跳过空闲时间。
- 模块 A/B 必须检查最终 CPIO 实际加载链和 guest `/proc/modules`，以模块确实缺席为有效前提。
- 可交互基线用 `--stock-control --no-bootseq`；`--no-observe` 会移除模拟 OSD，不是等效对照。

**slab 取证工具**：`FX30_QEMU_GDB=1` 启动后 QEMU 会开本地 Unix gdb socket（路径写在 run 目录 `gdb-socket.txt`）。两个 gdb 脚本由 `install.sh` 部署：

```bash
# 单页定点跟踪（FX30_SLAB_PAGE 可选页）
export FX30_SLAB_RUN='/path/to/run'  # 替换为启动输出中的 Run 路径
gdb-multiarch -nx -batch -x qemu/kit/slab-watch.py
# 备选：对两个目标 cache 动态挂有界写观察点
gdb-multiarch -nx -batch -x qemu/kit/slab-cache-trace.py
```

观察点会改变时序且不能覆盖全部写入，只用于独立取证轮次；navdriver 出现 `READY, settling` 后应立即 attach，否则可能错过早期破坏。相关 env：`FX30_SLAB_FULL_WATCHES`（上限 4）、`FX30_SLAB_PRIORITY_PAGES`。

## 故障排查

按这个顺序检查：

1. WSL 是否完整重启，内存是否充足，是否只跑一个 QEMU 实例。
2. initrd 是否为 plain `newc` cpio，不要 gzip。
3. 固件解包和打包是否在 WSL 原生 ext4 中完成。
4. `.sh` / `.py` 是否带 CRLF；必要时在 WSL 中执行 `sed -i 's/\r$//'`。
5. `ui-card.fat` 是否为全零残次文件。
6. 是否有旧 `navdriver` 偷吃 `/tmp/navq`。
7. `console.log` 是否进入 `Exception>` 或出现 `kernel BUG at mm/slab.c:2984`。

杀进程时避免匹配自身：

```bash
pkill -f 'navdriv[e]r'
pkill -f 'qemu-system-aarc[h]64'
```

后台驻留使用：

```bash
setsid nohup ... </dev/null
```

Windows 与 WSL 之间拷贝文件后用 `ls` 验证目标确实存在；`/mnt/e` 偶发静默失败。

## 真机部署警告

QEMU 验证只说明菜单链、取值链或运行时内存行为。真机固件补丁是另一条高风险路线：任何固件修改后必须清理 WBI（Warm Boot Image），否则相机可能从旧快照恢复。仓库不提供相机端固件刷写步骤。

### 2026-12-13 RAMFX 长时界面冻结取证

会话 `ramfx-native-20261213-111751-YGny` 在约 1,018 秒宿主时间时仍有串口和按键注入回执，但 LCD 不再响应，触控请求未消费。此前的 QEMU 临时 Lmat 修改已恢复至 Stock。guest `im.elf` PID 229 的 UI 线程 331（AppFw）实际堆栈为 `osal_valloc_msg_wait → uipc_oom → vpool_alloc`，主线程仍在 `osal_rcv_msg_tmo`。宿主 QEMU 仍运行，取证前未观察到内核崩溃。这确认了本次 UI 停顿的阻塞点，尚未确认池的 ID 或导致等待的资源所有权链。

冻结后尝试读取 `/proc/osal/minfo`、`/proc/osal/uipc` 触发另一次内核 Oops，后续采样应避开这两个节点。导航器在原已就绪的触控连续三次探测失败后，会保存 `ui-stall-*.txt`，用 `/proc/<pid>/task/<tid>/wchan` 与 `stack` 记录等待线程，并降低后续探测频率。网页会显示停滞提示。该改动用于定位问题和保留现场，消息池的根因仍待核实。

