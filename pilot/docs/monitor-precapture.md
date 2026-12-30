# FX30 6.01｜监看与预拍摄验收记录

> 历史记录。现行入口见[工作区说明](local-workspace.md)。旧路径按私有迁移表追溯，历史备份可能已不在本机，未经复核不可用于部署或恢复。


## 2026-12-29｜RAW 缓存归属与原厂交接（模拟后端，未上机）

- [托管路径](../modules/precapture/still_owner.inc)对半按留帧、淘汰、全按一次性交接和取消排空分别发出后端请求。不明结果禁止重放、重复释放、重新半按和卸载，只允许查询该票是否确实排空。UI 取消在提供方下一次轮询或显式排空时清理；不在界面线程执行机身操作。
- [五槽模拟](../modules/tests/test_still_owner.c)连续输入 40 帧，淘汰 35 帧，原厂消费者替身只收到 36–40，逐槽核对字节。验证了交接时取消、释放超时、存储回执先于排空、状态变化及重新挂接限制。Pilot Host 全套，菜单、ASan/UBSan 照片与 RAW 用例及三张合成 JPEG 回归通过。私有增量 `local/archive/experiments/precapture/photo_owner/run_001/`：预拍 `12b9bb58…`，菜单 `e37578ec…`，AArch64 / GLIBC 2.17。未替换实机。
- [原厂 MPR 调用关系](../modules/precapture/still-buffer-audit.md)显示 `AddStillCache/ReleaseStillCache` 用在文件头收尾，不能当作半按 RAW 池。仍需验证逐曝光的原厂引用与写卡完成映射，不能用传输事件当持久化回执。


## 2026-12-29｜Hi+ 压缩 RAW+JPEG：控制层移植（仅本地）

- [控制器](../modules/precapture/README.md)沿用现有预拍模块及 JSON 入口。名义 11 张/秒，按全按前已保留的曝光 ID 限时或限张；原厂提供方负责实际留帧、释放、交接、后续连拍与落盘。主机模拟 1 秒档 16 次输入保留第 6–16 次，22 份回执计 11 张；固定 5 张档 40 次输入保留最后 5 张。仅演示给定池容量下的控制逻辑，不是真机出片。
- `--profile` 复查仍为 Hi+ 压缩 RAW+JPEG，`--buffers` 复查分配/释放均 298，双卡无待写，已恢复 STBY。上次全按至复查不是连续观测；仍缺可靠 S1/S2、已核实的机身 RAW 队列和曝光到双文件的关联。未替换、未写入 AP/CP、未重启。
- Pilot Host 全套、菜单双语、照片及容量 ASan/UBSan、原件 getter 验证和三张合成 JPEG 回归通过。私有增量 `local/archive/experiments/precapture/photo_raw/run_001/`，预拍 `f8a1575f…`、菜单 `90b84e7e…`，AArch64 / GLIBC 2.17。此增量不含机身提供方，不能当作真机预拍成品安装。


## 2026-12-29｜照片预拍第二轮（只读检查，未替换）

- SDB `sd:/pilot/` 备份 `local/archive/experiments/precapture/photo_sdb_baseline/run_001/`：校验清单中 21 项逐一验证，外加清单和单独双读的布局 JSON，与上次 G 盘安装候选 23/23 一致。16 个启动模块，预拍 `ae7e0c0f96bd…`。仅说明卡文件，不推断运行版本。未写卡或重启；日后部署前须再核对并保留当前个人设置。
- [驱动与格式](../modules/precapture/still-input.md) 单拍切换到 Hi+ 后两轮双读一致，压缩 RAW+JPEG 未变。机主报告一次全按约 11–13 张；非精确帧率。拍后待机 RAW 统计两轮双读均为 `24/108/0/108/108`，两卡无待写计数。后续约 45 秒同窗两次半按，68 点含 19 点用户 AF=1，RAW 分配和释放均始终为 112；此前跨窗口 +4 不能归因于半按，尚无全按前曝光证据。实卡 Canvas `0076c9571129…` 无快门订阅导出。[事件来源](../modules/precapture/still-source-audit.md)、[主图缓存](../modules/precapture/still-buffer-audit.md)、[SSD 保存](../modules/precapture/still-storage-audit.md) 均未证明现成接口可组成完整预拍链路。当前不接管输入，不改变原厂连拍或 SSD 行为。
- Hi+ 实拍对照窗口：RAW 分配/释放由 112/112 到 144/132，槽 1 待写由 0 到 15，未采到 S2 高位；后续录像共识不明，停止采样。两次复查均为 `2/0/1/1`，非正常 STBY，未测排空。待写数不代表实际张数。
- 电平会话只保存严格早于全按的帧：同一微秒的尾帧剔除，其余有效帧保留。使用三张不同内容的合成 JPEG 核对顺序、字节和解码像素，另测同刻、迟到、取消和重名；无真机预拍出片。只读工具测试 14 项、照片 ASan/UBSan、菜单测试及同步后的 Pilot Host 全套通过。私有增量 `local/archive/experiments/precapture/photo_jpeg/run_001/`，预拍 `89efdb5a…`、菜单 `07e5de66…`，AArch64 / GLIBC 2.17，非可部署整包。

## 2026-12-29｜照片预拍 JPEG 候选（未部署）

- [照片状态取证](../modules/precapture/still-input.md)：6.01 原件核对五个 getter，SDB 待机两轮读回一致 `3/0/0/0/0`，识别为视频模式而非可拍照片。静态待机 → 半按保持 → 松开各三轮双读一致：`2/1/0/0/0` → `2/1/1/0/0` → `2/1/0/0/0`。关闭「半按快门AF」对照组（设置未独立核验）半按和松开各三轮双读与前一组一致。仅用户 AF 变化，尚不能认定为物理 S1。不读取 libObj，不自动拍摄、不写卡。
- [JPEG 接入](../modules/precapture/README.md)：模拟电平 + 1920×1280 合成基线 JPEG，三段输入，松开取消、全按保留三张、拒绝迟到帧和同名覆盖；保存文件逐字节、解码像素均一致。Host、ASan/UBSan（照片）、双语菜单、AArch64 / GLIBC 2.17 通过。私有增量 `local/archive/experiments/precapture/photo_jpeg/run_002/`，预拍模块 `a9616bad…`，菜单 `07e5de66…`，不替换整卡。
- 单张对照机主确认已出片，38 轮双读仅观察到 AF 起落。随后重复单拍专项窗口 38 组 456 点也未采到 S2 高电平（组内间隔中位数 40.75 ms，组间有空档）。不以该字段单独判定全按，不启用自动触发。
- [App32 事件回放](../modules/precapture/still-input.md)：核对原件发送、阻塞/定时接收和动作表，合成消息可区分完整周期与半按取消。仅离线，非真机快门订阅。另行核对原厂连拍缓存，不预设半按时必有成品 JPEG。
- 待验证：物理 S1/S2 时序、半按期间可追溯的主图缓存或编码源、写入端、实拍和休眠。没有完整来源时不启用。当前未部署，无需回退；后续试装必须重新备份在用包、校验清单并配套回退。视频预录列入后续计划，本轮不实现。

## 2026-12-29｜Canvas 1B、Monitor 与布局模块已加载

[卡 A 记录](menu-v3.md)：`A021B824F2FADA7A`，16/16、COMPLETE。保留原预拍、SDB 及视频模块。以下旧包的示波目视验收不外推至新包。

## 2026-12-29｜照片预拍与外录候选（视频预录延期）

- `76B84695DAE24472` 上使用 [SDB 只读探针](../tools/sdb_read.py) 校验四处 getter，连续两次双读都是 `0/0/1/1`（STBY）。未测实际 REC 边沿。`libObj` 快门读数不在 SDK 允许范围，返回 RANGE，未绕过。还不能在机内预拍或录制到 USB。
- 候选 `464490C986B2012B`：`pilot_precapture.so` 56b5190f…、`pilot_usbssd.so` 1582c07b…；七行菜单、Monitor、USB Storage 均与机上字节一致，原 18 项备份校验通过。私有目录 `local/evidence/measurements/opd/guard7/run_004/`。交叉编译 AArch64、仅 GLIBC 2.17、无 TEXTREL。完整 host、ASan/UBSan、原件指纹与[合成 AVC 预录拼接](../modules/precapture/README.md) 通过。未更换 SD、未重启、未修改 AP/CP，无需回退。
- 真机下一步：保持 Wi-Fi SDB，空口和单独接 E61 分别读 USB 角色、UDC、PORT1、枚举与盘；另一轮在视频模式由机主手动开始/停止录制到原卡，按 `python pilot/tools/sdb_read.py rec --count 15` 对照 STBY → REC → STBY。只在环境中提供 SDB_TOKEN。探针不触发按键、不同步读帧，不证明写卡成功。休眠、WBI 和冷启动均未测。

## 03 监看工具

### 2026-12-29｜Canvas 1A 本地候选（未部署）

`PILOT_MONITOR_LAB=1` 构建时自动加入 `pilot_canvas.so`，相对加载顺序为 MenuUI → Canvas → Monitor 0.5。默认包不含后两者。MenuUI 仅保留经校验的 LCD 宿主和原有刷新入口；旧 `menu_opd.inc` 不再注入。Monitor 是唯一 OPD 采样者；Canvas 专属 `pilot_fx30_canvas_monitor_v1` 同步转换 336×180 直通 RGBA4444，复用一个 Sprite，LCD 面板仍在 (22,284)，170×94。这是 1A 对照件的边界。后续 [1B 本地开发件](nonvideo-matrix.md) 增加双槽 SharedCanvas、独立代次、位置和缩放接口；默认几何不变。没有接管原厂触控，未做新一轮真机验收。

首次快照后，后台每次采样至少间隔 125 ms，须有本层新的 LCD 消费反馈。排队、EVF 和失效句柄不计。父节点脱离或刷新间隔超过 2 秒时作废旧显示，等待有效 LCD 宿主后重新申请并采样。此间隔是本地保护，不是 WBI 或电源事件通知。Off 仅清本层；缺 Canvas 不退回直绘。

本地验证：锁定上游 `827b900` 的 host 套件、设备 V3 菜单专用测试、四种模式 × 两条曲线、透明度、重绑、反馈门控、Off、两份历史 OPD 样本回放；相关 ASan/UBSan 通过。冻结设备 SDK 的独立原版导航测试在改动前即有第 243 行断言失败，未改此测试。默认包 10 个模块，Monitor 包 12 个模块。历史机上记录只代表旧版。待进入取景反复测明暗、切换、清屏、休眠、WBI 和拔电恢复。回退时按原备份整组恢复菜单、Monitor、Checks、配置和清单，去掉新增 Canvas，禁止混装。


### 2026-12-29 Monitor 0.4.0｜原生 LCD 图层和按需刷新

- `BF8336D74A369EE2`（旧快照版）：SDB 回读 18 项一致，14/14、七行列表通过。首选 Luma 得到 44×30 Avg 105，Luma / Parade / Wave 分别提交 168 / 168 / 492 个矩形。用户只见过一次图，之后只见 `OPD panel accepted`。手动刷新平均值 140→138，不代表图形刷新。不能把提交日志当作可见性证据。
- `76B84695DAE24472`：保留七行菜单构建；SDB 仅更新 SD 上 `pilot_menu_ui.so` (`22f414ae…`)、`pilot_monitor.so` (`949294ee…`)、`pilot_usbssd.so` (`3664cfab…`) 及 `SHA256SUMS`，重启后 14/14、COMPLETE、LCD hook=1，18 项全部回读通过。未刷 AP/CP。私有证据 `local/evidence/measurements/opd/guard7/run_001/{final,live}（旧 pre 缺失）`。回退时先停止拍摄、关闭示波器，在关机状态用读卡器恢复 `pre` 的上述三件和配对 SHA256SUMS，校验后再开机。
- `tools/menu_opd.inc` 通过 FX30 的 libObj 符号构造一个私有 Sprite，位置 `(22,284)`，尺寸 `170×94`（以 640×480 计）。不修改原厂直方图。核对 FX30 6.01 `libObj.so`（b8c1cd83…）中 `Widget::initSprite`、父节点读取、Sprite 容量与可见性；控件复用时也核对父节点，只有经过 SDK 校验的 LCD presenter 可以重绑。菜单首次收到图形时尝试接入 `WidgetSystem::updateFrame`，位置来自 stock `appFw.so`（72d9136f…）的 AArch64 JUMP_SLOT 0x47d0eb8，必须与已解析的 libObj 目标一致，SDK 只在进程内匹配替换，冲突保留 presenter 路线。后台只请求异步重绘，不使用缓存的原厂控件或直接画 framebuffer。
- 首次选择非 Off 仍按需采样，LCD 回调计数前进才追加采样，每次至少间隔 125 ms；每次双读、验证固件及表项。相邻采样不保证是不同传感器帧。Off / 切换 / 解绑会丢弃旧会话的迟到结果，失配及持续不稳定时清屏并停止。无启动采样或 CP 写入。仍是候选测光网格的列轮廓，不是逐像素视频示波器。`FX30_OPD_FRAME` 表示 UI 刷新路径；`FX30_OPD_LIVE` 表示样本；`FX30_OPD_LCD` 表示 UI 提交，三者不等于用户确认持续可见。
- 新包 SDB `inspect/four-modes.txt` 最近一次启动段：`FX30_LIST_7 rows=7`、`FX30_OPD_FRAME update=1`，首次直接选 Luma 自动 44×30 Avg 85。未点 Source，四模式均有连续采样，Parade 449→827→1297、Wave 173→120→116、Hist 119→69→64；提交序号到 244，绑定次数到 12，`via=frame` 和 `via=LCD` 均命中。说明输入、重绑、原生提交已运行；不是 LCD 可见帧率或肉眼验收。
- 用户真机目视验收 `76B84695DAE24472`：退出菜单后图形持续显示，随画面明暗变化，切换其余三种图形也正常。该结论不包含录制、休眠或断电恢复。
- Host 测试含同地址脱离重绑、可见性、帧回调、真实线程明暗变化、无 LCD 反馈暂停、Off、固件失配和外部源互斥；ASan/UBSan、两组样本回放、冻结 SDK 菜单回归和 AArch64 GLIBC 2.17 检查通过。真机验收：03 → Scope → Luma，退出菜单后遮挡再移开，不按 Source；切 Parade / Wave / Hist；Off 后确认消失，重新开启并重复进出菜单。录制、休眠、WBI、拔电后行为仍待验证。
- 同轮仅保留[照片预拍](../modules/precapture/README.md)的有界缓存与交接接口；视频预录接口已从活动模块移除并列为后续计划。USB SSD 见 [USB 实测](usb-ssd-fx30.md)。以下为历史记录。

### 2026-12-29 FX30 6.01｜10/14 加载故障修复与七行菜单复测

- 故障包 `681E1C75C16B8FB3`：第 10 个 cardspeed 正常，Monitor `f891963b…` 在第 11 个模块 dlopen 时缺 `GLIBC_2.34`。加载器关闭可选功能后，`tools/menu_rows.py` 所需的临时绘制补丁也会被拒绝，回退到原生四行。不要用该故障包回退。
- 使用 FX30 menu-root、冻结 SDK，Monitor 的 `dlsym` / `pthread_mutex_trylock` 限定 AArch64 GLIBC 2.17。公共单模块构建先校验再发布；故意用高版本库重链的负例已被拒绝，旧产物未被覆盖。Host、ASan/UBSan、两组样本回放及菜单测试通过。菜单重建与卡上 `00b38766…` 字节相同，未替换菜单或启动清单。
- 只更换 SD `pilot_monitor.so`（`b2ddbf3817772e329695a85599724c366d97992953152ea514bad54ef6ad6cee`）和 `SHA256SUMS`。SDB 重启后 `B8FB816C2D1152BC` 新启动段 14/14 status=0、COMPLETE、`FX30_LIST_7 rows=7`，无恢复失败日志。七行指 Pilot 列表容量，03 本身只有四个选项。回读与日志在私有 `local/evidence/measurements/opd/guard7/run_003/live/`；如需回退到本次更换前的卡文件，同目录上一级有配对的 `d4c54cf7…` 和校验文件（该中间版未开机验收）。
- 启动不读 CP；首次选非 Off 示波模式自动尝试采样，OPD Source 可手动刷新。当前 44×30 候选中带符号读数不在 0…4095 时按零处理。本次首次 Luma `OPD auto snapshot: 44x30 Avg 112`、`OPD Scope val=1`。这只证明采样和选项生效，非 LCD 波形显示；当前清单没有 Canvas provider。以下是历史记录。

### 2026-12-29 Monitor 0.3.0｜FX30 6.01 单次采样，已写卡，待重启

本次 SDB 只读 CP，未写 AP/CP。两处代码特征符合基线，测光表项 0 有一份 0x25800 分配，表项 1 未分配。0/1 两个 bank 均有动态数据；同一区间由接近 -2 到约 725，未同步记录曝光条件，不能代替受控明暗对照。两个样本均显示 176 个 16 位字的行对间距比 192 更吻合；5280 字后进入尾部，采用 **44×30 候选**。小负值 -16..-1 按黑位截零，其他越界拒绝。SDB 分块读取不是同步一帧；离线回放两组均值 223/220，四面板和 ASan/UBSan、Host 回归通过。样本仅在 `local/opd-only/grid-h9vqbhqt`。回放工具 `opd_preview 44x30 709` 输入仅前 10560 字节。

`PILOT_MONITOR_LAB=1`，在未绑定外部提供方时按 03 → OPD Source，才通过 SDK 只读 bank 0。严格核对两处固件特征与本次实测分配，前后表项必须一致，两遍数据相同且有尾标，失败清除样本，不轮询、不自动重试。`44x30 Avg N` 是本次格点原始四通道平均值，不是 IRE、实时帧率或出图证明。`OPD map mismatch` 提示重启或换模式后分配可能变化，必须重新验证，禁止猜址。重启后的 producer trailer 会变化，不再作为布局判断条件。`OPD busy; retry` 可手动重试。读取成功后可选择曲线和示波模式；`pilot_monitor_copy_snapshot_v1` 仅渲染快照，仍缺 LCD 呈现与数据新鲜度验证。

仅替换卡一 Monitor `397b4644…` 和 SHA256SUMS，19/19 加校验文件读回一致，14 项启动清单不变。回退使用 `local/evidence/measurements/opd/snapshot/deploy/run_001/before（历史路径，前像已缺失，不能用于恢复）` 的匹配模块和校验文件。未重启；下一步验证菜单采样延时、亮暗亮、切模式、休眠及重启后的状态。下文为此前版本记录。

### 上游 Canvas 路线：示波不要求 LCD RGB 帧

本地 `pilot/upstream` 827b900。`modules/pilot_canvas/canvas_target.c` 只注册 A6700 2.00、A7C II 2.01；菜单支持 FX30 不代表 Canvas 支持。`pilot_canvas.c` 工作线程约 10 Hz 请求 `canvas_cp_read_opd`，`canvas_cp_sensors.c` 从测光网格解码 RGGB，选择 WB/色彩矩阵与 Rec.709 或 S-Log3。`canvas_scope_widget.c` 的 Luma/Parade/RGB Wave 是每列最高四格均值曲线，RGB Hist 是各 32 桶；不是逐像素视频波形。`canvas_scope_raster.c` 生成独立 RGBA4444 纹理，菜单 `pilot_lv_text_widget.inc` 提供 Canvas 宿主挂接。原厂直方图控件参数不是这条链的输入。

`modules/monitor/opd_scope.h` 为独立离线处理，`opd_curve.h` 保留上游 MIT 声明。输入严格限定为完整小端 12-bit 样本（44×32 或 48×26，每格 8 字节、分两行），WB 关闭。不猜机型、地址、活动行或尾部；不合规整组拒绝。`modules/tests/test_opd_scope.c` 主机、ASan/UBSan 和 AArch64 编译通过。本地 `local/modules/precapture/lab/compare_opd.c` 提取上游对应函数，对 128 组模拟网格的 RGBY 列曲线和 RGB 计数逐项比对一致，不含显示平滑、白平衡或真机校准。

### 2026-12-29 OPD 集成候选（未部署）

03 前三项为 OPD Scope、OPD Curve 和 OPD Source。`pilot_monitor_bind_opd_v1` 建立独立会话，首份有效网格到达后才能选择模式。`pilot_monitor_submit_opd_v1` 返回 1 才可显示 336×180 RGBA4444 面板，返回 0 不可沿用旧图。暂停、切模式、失去 LCD 独占时先停止回调并解绑，恢复后验证来源再重新绑定。没有 FX30 测光提供方和 Sprite 接口时保持 `No OPD source`。OSD 仍用英文。

本地基线校验（在 pilot 目录，用 WSL 二进制重定向）：

```sh
python3 tools/opd_layout.py /path/to/cpapp-b.bin
cc -std=c11 -O2 tools/opd_preview.c -o /tmp/opd_preview
/tmp/opd_preview 44x32 709 < grid.bin > scopes.ppm
```

校验器只接受指定 SHA-256 的离线副本。Thumb 静态证据（镜像基址 `0x108000`）：`0x7b101a` 对 0/1 和 2/3 分别使用 `0xa000`、`0x7400` 间距。两份布局中 4cmap/hmap/smap/ccout 的相对偏移为 0/0x2d08/0x4390/0x4ed8。`0x2b5432` 的 +0x48 是 map 对象内 smap 字段，不是表项；`0x7b3544` 读取的表项步长 0x70，+0x58/+0x60/+0x64 分别为地址、单份大小、数量。`0x2bdb76`、`0x2bb876` 分别取表项 0、1，表项 2 进入另一构造，不能套用其他机型的槽 0/2。11264 字节网格只作为 4cmap 候选，并未证明布局、活动 bank 或真实曝光响应。预览器不读机身，左上至右下为亮度、分列 RGB、叠加 RGB、RGB 直方图。

### OPD-only 替换版（2026-12-29，未部署）

仅需 `PILOT_MONITOR_LAB=1`。Monitor 0.3.0 不再导出 RGB 接口，不加载 lvframe，不注册 LCD/EVF 帧通知，不再轮询原厂直方图。菜单可独立初始化，来源缺失时选项退回默认值。旧版像素级伪色、参考线和 LCD 校色已移除，不由测光网格模拟。需验证 FX30 实际测光源、曝光响应和 LCD 叠加生命周期。旧链路见[历史取证](lvframe-forensics.md)。

## 04 照片功能

2026-12-29 集成候选新增 [S1/S2 电平与多段照片接线](../modules/precapture/README.md)。`attach_levels_v1` 后必须先观察安全松键，`sample_v1` 半按生成本轮票号；`parts_v1` 接受 1–32 段，按拍摄时间检查窗口，拒绝旧票号。全按仅冻结一次；互锁失效停止后续写入。上游 `comp_photo` 的 JPEG 说明不证明 FX30 半按有编码照片。不能用 LCD 或 OPD 数据代替。

`precapture/precapture.h`：由提供方在安全空闲时绑定写入回调或专用 POSIX 目录 FD。打开后半按开始，推入带单调微秒时间的完整编码照片；提供方须定时 tick，30 秒超时、时钟倒退、释放、改时长或退出时取消。1/2/3/5 秒为时间上限，最多 32 帧、64 MiB 载荷，先淘汰最旧帧。全按前松键丢弃缓存，全按后松键不撤销保存；写失败停止，已保存文件保留，不重试。取消不能撤回已开始的单帧写入。目录写入使用独占创建，按 JPEG 首尾标记选 jpg，否则 bin，不登记 Sony 媒体库。实际机身快门、照片帧源、写卡目录与拍摄互锁均未接入，不能当成机内 RAW 预拍。无后台自动恢复。

异步提供方：`bind_v1` 或 `bind_dir_v1` → 关闭状态 `attach_v1` → 菜单启用 → `event_v1(HALF)` → `frame_v1` / `TICK` → `FULL` 原子冻结并由工作线程顺序保存 → `RELEASE` → `status_v1` 确认结果。`ABORT` 最多等当前帧结束。停交后 `detach_v1`；忙时不取消，待写入结束再解绑。非零会话号隔离旧事件。写入端要使用专用目录，不得绑定原厂媒体目录。仅手动 sink 不是快门提供方。

## OPD-only 验证与回退

Host 全套、独立初始化、符号检查、双语菜单与设备构建通过。`local/opd-only/pack` 是 14 模块候选，未含 SDB 和个人配置。替换时须核对现有清单、配置和整包备份；不要沿用带 lvframe 的旧清单或覆盖个人模块。恢复使用原配套菜单、清单及模块。未做真机部署。

## 历史双路线验证与回退

`local/opd-integration/SHA256SUMS` 为本地六件增量清单，不是整卡包。默认无 Host LAB、无自动直方图序列；未更新机身。Host 全套、设备菜单构建测试、PC 捕获与预览 9 项通过。AArch64 六件 GLIBC 最高 2.17、无 TEXTREL，复制后哈希一致。回退时使用原完整匹配包，不替换模块清单。以下为此前候选。

## 历史 LCD 候选验证与回退

- `af41abb` 加 2026-12-29 工作区。Host `modules/tests/run.sh` 用仓库匹配的 upstream 全部通过，包括先更新后 dlopen、探针/监看双 SO、模拟 RGB 叠加和解绑、预拍异步取消、USB 只读及 LAB 测试。冻结 SDK 自带导航旧断言 `:243` 仍失败；单独用它构建设备菜单，原始哈希 `da953d82…`、V3 和双语测试通过。
- WSL ext4 六件 `menu_ui/lvframe/monitor/precapture/usb_storage/usbssd`，AArch64、GLIBC 2.17、无 TEXTREL。`pilot/local/modules/precapture/lab/` 为私有增量测试件，不含 Host 控制、整卡清单或个人配置。未验证真机显示、机身按键、实际照片或写卡、热插拔、休眠/WBI/拔电冷启。无自动重放。
- 本轮未上卡，无需设备回退。后续受控试机前先确认 Standard，完整备份卡一模块、配置和清单。异常时停测、关机离线恢复同一套备份，保留原 SDB 配置；不热替换 SO。

## 历史验收与回退（不同版本）

- WSL Ubuntu ext4 交叉编译；`modules/build-sync.sh` 独立开关 PILOT_MONITOR_LAB、PILOT_PRECAPTURE_LAB 默认 0；验证双关/双开，三份新 SO 二次构建逐字节相同。通用构建清单不等于机主定制清单。
- 菜单 Host、`modules/tests/run.sh`、视频实验回归和原厂描述表比对通过。新增用例覆盖输出边界、色阶、参考线、LUT、取消、超时、环形淘汰、写失败和同名保护。Python 9 项通过。未验证机身、性能、真实 SD 卡写入或录制。
- `local/monitor-release` 定制覆盖包：两包均保留 SDB、原 ADC14 write-sync 和卡速限制解除模块，不含 Wi-Fi 密钥，不启动 fwverify 或闪光灯。default.zip 使用关闭 OG 实验的 videomodel，不加载两新模块；experiment.zip 沿用此前 OG 实验版并加载两新模块，选项默认关闭。两包均检查 AArch64、GLIBC ≤2.17、FX30 标记、入口、ZIP CRC、包内 SHA-256。
- 未覆盖 G。部署前完整备份卡一；先显式回标准模式，关闭自动恢复，关机离线操作。恢复时用原备份还原清单、SO 和偏好，或用 default.zip 回到非 OG 实验构建。保留原 wifi.conf，重新冷启动。默认包不是原厂固件。
