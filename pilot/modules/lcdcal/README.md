# FX30 LCDCal · 取景试验、校色试算与显示测试

## 0.7.0-live-lab · 三场景采样与照片取景整屏试用（单独构建，尚未上机）

这不是色卡叠加。实验版用原厂后屏输出路径请求一次真实取景整屏变换。首轮只允许**已保存的红色 ±1…±6，其他七项均为 0**；转换必须只改变 `matrix[0]`（原值 512）。红色是待实测的通道假设。八项联合调色仍限参考色卡、只读试算及离线回放。未开放回看写入、视频写入、长驻写入、开机重放或自动恢复守护。普通版本不编译写入部分，`build-sync.sh` 拒绝实验开关。

### 只在电脑上验证

在仓库根目录运行。第一条只用合成数据；其余使用已迁移的私有快照、符号库和实编模块，不连接相机。回放需要 Unicorn 2 和 pyelftools；本机 `.venv` 已有 Unicorn，pyelftools 位于 `modules/lcdcal/dependencies`，用 `-B` 防止在依赖目录重建缓存。

```powershell
python -B -m unittest pilot.tools.tests.test_lcd_read_sdb pilot.tools.tests.test_local_snapshot
python -B pilot/tools/verify_local_snapshot.py
if ($LASTEXITCODE) { throw '快照或索引校验失败' }
$prior = $env:PYTHONPATH
try {
    $env:PYTHONPATH = (Resolve-Path pilot/local/modules/lcdcal/dependencies).Path
    .\.venv\Scripts\python.exe -B pilot/tools/lcd_ap_replay.py
    if ($LASTEXITCODE) { throw 'AP 回放失败' }
    .\.venv\Scripts\python.exe -B pilot/modules/tests/lcdcal_aarch64.py pilot/local/modules/lcdcal/releases/v0_7_0 pilot/local/firmware/device/fx30_601/files/cp/cpapp-b.bin
    if ($LASTEXITCODE) { throw '模块回放失败' }
} finally { $env:PYTHONPATH = $prior }
```

私有包在 `pilot/local/modules/lcdcal/packages/lcdcal_v0_7_0.zip`，包内历史说明保留原样，以本页和 [验收说明](live-lab.md) 为准。旧卡备份 `device/backups/lcdcal/run_001/` 只保存当时替换涉及的文件，不是完整卡镜像；`logs/tests/lcdcal/card/run_001/` 是旧日志，不代表当前状态。原始基线单独保存在 `device/calibration/lcdcal/lcd_live.bin`，不打入发布包。以上私有相对路径均以 `pilot/local/` 为根。

### 新增：退出菜单后按场景采样

- 「实时取景校色」可检查照片和视频取景，「照片回看校色」可检查单张照片。两页共用最后一次检测结果。「源表试算 → 读取最近采样」只取后台已经算好的结果，显示场景和十六进制页面号、矩阵首项、首路曲线中点及变化数；「只读校色试算」则在**菜单内**重新读表。两者均不写 CP。换组、改草稿、停止、新任务或失败后不得沿用旧场景。结果是历史采样，不跟踪镜头画面，也不是显示器测色值。
- 所有检查都要求同包 MenuUI 的 `pilot_fx30_lcd_menu_v1` 表示已离开 Pilot 列表。取景还要有 `pilot_fx30_lcd_updates_v1` 新更新；单张回看不借用取景计数，要求同一页面连续三次稳定。照片取景、视频待机、单张回看分别要求 `(system_mode, CP extra)=(2,0)/(3,2)/(4,0)`，同时匹配页面模型、输出与源表。仅照片取景检查产生 60 秒内可用一次的试用资格；重试、取消或其他场景均需重新检查。
- `python -B pilot/tools/lcd_ap_replay.py` 使用 `pilot/local/analysis/ap/fx30_601` 和经 SHA-256 核对的 `appFw.so`，验证 26 个模型描述符、9 个 AP 调用、8 个虚槽及其重定位和 4 个 CP 调用。原厂 `0x2191ad0` 片段经 `0x21736f4` 选择顶层 presenter、调用槽 3 读取页面号，`0x2191b0c/10` 先后写影子和主值。模拟通知函数、6 种合成页面栈：空栈 `0x407`，取景 `0x00`，单张 `0x20/23/25`。这不能证明实机每次切页都及时发布，尤其不能把两个零直接当成有效取景。
- `--view-only` 与 `--view` 分别只读 AP 或在两轮 AP 之间增加 CP 采样。`ap_view.foreground` 要求 `candidate`、顶层双值 `0x83694b0/4`、`monitor_off_for_disp_mode=0` 相互吻合；切页不稳拒绝，值不符返回 `unknown`。`--live-base` 只接受合格的照片取景。`power_supply_type`、`lcd_brightness_limit` 和 `lcd_ad_value` 取代旧推测名，旧 JSON 键仅为兼容。现场先验证正反场景，再考虑试用。

### 试验约束

- 见 [白天验收与恢复](live-lab.md)。没有本机独立只读采集的 `lcd_live.bin`、当次合格的取景检查、已保存且与卡一致的参数以及手动确认，都不启动校色写入。基线为 `FX30LV01` + 312 字节校色值 + 21 字节辅助值，逐字节核对，不以摘要前缀批准写入。文件不是签名或机身唯一标识。
- 配套 MenuUI 仅在原厂 LCD presenter 更新且不处于 Pilot 菜单时累加序号；强制重绘和 EVF 不计。工作线程在 10 秒内等到两次不同采样周期的新更新，同时检查照片取景模型、手动亮度 0、STBY、后屏输出、CP 活动路由及签名。刷新回调不是传感器帧计数器，也不能证明面板独占或物理显示。
- `live.inc` 用 SDK `cp_mem.patch` 比较前像，只写 CP RAM 的一个对齐矩阵字（相邻半字不变）和通道 0 的刷新请求 `0→1`。不改 CP 指令、曲线、辅助表、PDT 或 MMIO。`0xb32efa` / `0xb330c4` → `0xb0f2cc` 遍历通道，`0xb0f2e4` → `0xb2d0ac` 检查 pending，`0xb2d0ce` 调 `0x4fb230`，其他回调结束后 `0xb2d0ea` 清零。SDK 锁不能与 CP CPU 互斥，pending 清零不是面板读回，调度周期、缓存一致性及物理隔离未知。
- 等待清零有界，随即比对并恢复源字、复核整个采样，不将变换留在源表中等满 3 秒。约 3 秒后或提前停止时，仅在顶层仍为 0、照片取景布局及输出仍匹配时再请求原色刷新；只允许菜单标志变化，不接受未知页面。若原厂先刷新，效果可能短暂或不可见。未知、混合、失去路由或时间异常时不盲写，不能确认恢复则锁止。无条件断电恢复、休眠中断恢复和外部任务并发安全均未证明。

### 单独构建与本地回放

使用 WSL ext4、冻结 SDK、相机 sysroot 和独立的空输出目录；不经整卡打包脚本。`PILOT_A6700_SYSROOT` 与 `PILOT_SYSROOT` 都指向 FX30 sysroot。

```bash
export PILOT_LCDCAL_LIVE_LAB=1
bash pilot/modules/lcdcal/build.sh "$out/standalone/pilot_lcdcal.so"
PILOT_LCDCAL_EMBED=0 bash pilot/modules/pilot_canvas/build.sh "$out/standalone/pilot_canvas.so"
PILOT_LCDCAL_EMBED=1 bash pilot/modules/pilot_canvas/build.sh "$out/embedded/pilot_canvas.so"
bash pilot/modules/menu_layout/build.sh "$out/shared/pilot_menu_layout.so"
bash pilot/tools/build-device-menu.sh "$PILOT_SDK" "$out/shared/pilot_menu_ui.so"
unset PILOT_LCDCAL_LIVE_LAB
```

`python -B pilot/modules/tests/lcdcal_aarch64.py <包目录> <cpapp-b.bin>` 需要 Unicorn 2 和 pyelftools，执行两种实编 DSO 的菜单、工作线程与原厂 Thumb 调度片段。AP 模型、回调、时间、文件、传输和寄存器均为模拟；原厂三个非颜色调用跳过，未执行完整 CP、QEMU 或机身会话。两份 CP 镜像均得到红 +6 首项 512 → 573 → 512、模拟寄存器页 4096 字节一致。主机测试含无更新、过期、切页、HDMI、录像、亮度变化、前像冲突、错误回执与恢复失败闭锁。

## 0.5.0 · 普通只读版

LCDCal 可内嵌在 `pilot_canvas.so` 或作为独立模块 `pilot_lcdcal.so` 构建。**只变换自己绘制的参考色卡和测试图**，没有接管机身后屏或写入原厂校色表。`checks` 的「液晶屏校色表」仍是只读命令表检查，不是面板基线。请勿将参考卡预览作为 HDMI 隔离、色准或实际出片验证。

### 普通版使用

- 分组菜单：**回放与显示 → LCD 校色**。布局 v2 用 `"playback_items":["lcdcal","aspect","status"]` 前置，`"lcdcal_visible":false` 仅隐藏分组快捷入口；模块管理中仍可访问。内嵌版沿用 Canvas 启动槽，独立版使用 LCDCal。
- **校色预设**：A / B / C。常规调整分组保留在内存，切换预设不会自动保存。
- **实时取景校色 / 照片回看校色**：首页标明「只读试算」。两页共享同一份最近的源表试算结果，并非分别采集取景和回放。进入后选「只读校色试算」，用当前草稿计算矩阵首项、首路曲线中点及 156 项中的变化数。结果是源值 → 试算值，不是面板读回。换预设、调参数或重绘会清空，切换亮度/页面后请重新手动读取。整屏校色仍标明「暂不支持」。
- **参考色卡**：开关与显示方式分开；可选 24 色卡、16 级灰阶、RGB 色条、纯色（白、黑、灰、红、绿、蓝）。灰阶、RGB、纯色测试会直接开启色卡。显示方式为原始色卡 / 调整后 / 左原右调。对比时每块左半原始、右半调整后。返回取景查看。切换预览或关闭色卡不丢失草稿。「色卡已提交」仅代表 Canvas 接收。两槽均占用时先关闭构图或示波器。
- **全屏色卡**：在参考色卡第七行选择。默认居中，开启后在 640×480 画布上绘制，24 色保留分隔条，灰阶、RGB、纯色铺满画布，试调时不叠加参数条。它只切换尺寸，仍需打开「显示色卡」或选测试图。全屏遮挡取景，请在待机下操作，退出前关闭色卡。
- **更多操作 → 校色状态**：按中键查询本次提交的图层和序号。「图层已绘制」表示原生 Sprite 调用已经完成，不证明屏幕发光、色准或外屏隔离。新帧排队、控件脱离等待重建或旧 Canvas 不支持查询时只显示「色卡已提交」。
- **调节参数**：上下选择色温、色调、饱和度、对比度、Gamma、红、绿、蓝，中键打开原生选择器，上下选值、中键确认。−7 至 +7，零为中性。无需先开始试调，不拦截原厂左右键。选择器打开失败不循环改值。
- **保存预设 / 更多操作 → 撤销更改**：只有保存会写入并回读当前组。成功提示「已存卡，未应用」，不代表机身 LCD 已改变。普通撤销回到已保存值；试调中撤销回到试调前的草稿。保存失败先检查卡上文件，写后校验失败的预设在成功重读前禁止再写。
- **更多操作**：临时试调记住当前草稿与显示模式，开启调整后预览（居中模式带八项参数条）；保存或撤销恢复先前显示模式。切换预设、从卡重读会结束试调。画布提交失败回滚试调。全部归零仅清零八项参数。从卡重读需确认，会放弃当前组未保存更改。
- **复制预设 / 恢复默认预设**：复制只切换到目标组的内存草稿，不写卡，拒绝相同组、无效组、目标有未保存调整或仍在试调的情况；恢复默认需确认，清零当前组草稿、关闭色卡并恢复默认色卡选项。两者仍需手动保存。检查「校色状态」查看操作结果。
- **实体色卡与照片回看**：此版不能对机内回放或取景图像调色。电脑端 `pilot/tools/nonvideo_editor.py` 的「打开照片」可用拍下的色卡照片模拟调节，不能证明机身屏幕已校准。
- 卡上预设目录：内嵌版 `pilot/modules/pilot_canvas/`，独立版 `pilot/modules/pilot_lcdcal/`，文件 `lcd_a.json`、`lcd_b.json`、`lcd_c.json`。兼容 `pilot/tools/nonvideo_editor.py` 导出的顺序和格式，例如 `{"version":1,"lcd":[2,0,1,0,0,0,0,-1]}`。最多 160 字节，UTF-8 无 BOM，固定字段顺序，八个整数。缺失按中性处理；损坏、读错、外部参数被改动时拒绝覆盖。保存后重新读取并比较。失败仅保留内存中原先确认的值，不保证断电时文件原子性，编辑前请备份。重新加载模块不会自动显示色卡。

## 构建与验收

WSL ext4，使用冻结 FX30 SDK、相机 sysroot 以及独立空输出目录，按 `modules/build-sync.sh` 设置环境变量：

```bash
# 满槽设备：复用 Canvas 的启动槽和文件目录。
PILOT_LCDCAL_EMBED=1 PILOT_MENU_LAYOUT_LAB=1 bash modules/build-sync.sh
# 独立构建，不能与 EMBED 同时启用。
PILOT_LCDCAL_LAB=1 PILOT_MENU_LAYOUT_LAB=1 bash modules/build-sync.sh
```

需要同版 MenuUI 和 Canvas。构建自动带入 Canvas，核对 `pilot_fx30_canvas_rects_v1`；旧 Canvas 缺少该入口时不退回 4 位色块。24 色卡通过 `pilot_fx30_canvas_rects_v1` 提交 25 个普通或 49 个左右对比的 8 位 RGBA 矩形，试调时为 50 或 74 个（含参数条），不改原有像素 API。模板包不包含个人 SDB，请勿整体覆盖相机卡。启动上限仍是 16。内嵌版仅注册 Canvas 自己的七项菜单，不添加独立启动项；预览注册失败不阻断构图和示波器。回退时恢复配套菜单、画布、布局模块、布局 JSON 及校验表；内嵌版不改清单、AP、CP 或原厂设置。

### 真机菜单验收（待测）

1. 从「回放与显示」进入，首页应有七行。取景、回看均为「只读试算」；进入后整屏校色为「暂不支持」。无 HDMI、STBY、手动亮度 0，空白预设应为 0/156；红 +6 后重新试算，记录原值与变化数，撤销后再测。读数拒绝时不应保留旧结果。按 MENU 返回原行。
2. 开启参考色卡，选择左原右调，色温选择 +2。回取景比较每块左右颜色，按 MENU 再返回确认恢复；切换居中/全屏、灰阶、RGB、纯色检查图案；返回菜单查询「校色状态」。关闭色卡确认释放。
3. 使用空闲预设试调，先撤销，再测试复制和取消重读；不选保存时不应改动卡上文件。确认取景的峰值和斑马线仍按原厂分配工作。

### 0.5.0 本地验证（未部署）

- `source.h` 只持有 CP 读取回调。手动检查先核对 AP 四个录像状态和三个输出模型描述符及读值，拒绝非 STBY、HDMI、强制输出；再核对 FX30 6.01 CP 取数、分发及回调表的 8 处签名、两轮稳定的通道、刷新标志和源表，最后复查 AP。签名不是固件全量校验。无轮询、不取 MMIO、不改 CP、PDT、亮度或输出。没有安装自动重放；休眠、暖启动、断电后都不能假定原读数有效。色卡的控件重建与校色表恢复是两件事。
- `tests/test_lcdcal_source.c` 可额外传入 `cpapp-b.bin` 验证签名字节，动态状态仍由 fixture 提供。模拟红 +6、零调整、逐次读错、第二轮漂移、录制、HDMI、读后输出变化；与 `lcdcal`、`lcdcal_output`、`lcdcal_module`、`lcdcal_recovery`、`lcdcal_canvas`、`canvas_fx30`、`menu_opd` 一起通过常规及 ASan/UBSan 测试。MenuUI V3 及中英文标签通过。未运行全仓回归。
- `python -B pilot/modules/tests/lcdcal_aarch64.py pilot/local/archive/modules/lcdcal/v0_5_0/run_001`（Unicorn 2、pyelftools）。在隔离内存直接执行两份 AArch64 成品的初始化及菜单回调，模拟导入的 API、数学库和画布，检查红 +6、全屏左右对比、灰阶/RGB/纯色与释放，两个版本提交矩形逐项一致。生产 Sprite 路径另由 host 模拟控件验证。不是相机、系统启动或动态链接器实测。

### 验证边界

- **本地编辑版，未部署**：`tests/test_lcdcal_module.c` 覆盖预设隔离、过期事件拒绝、调整、对比、保存、取消和画布失效；`test_lcdcal_canvas.c` 在模拟 LCD 控件上验证独立 DSO 和内嵌版经过生产 Canvas 时的 24 色、左右对比、指示条、控件重建与释放。以上通过常规和 ASan/UBSan 检查。另已验证 AArch64 / GLIBC 2.17 构建、配套菜单及双语标签。
- 0.4.0 采用七项首页，菜单同时识别旧六项注册；模块开关留在模块管理与未分组的原生入口。使用原生菜单数值选择，移除 0.3.0 单行按键微调。`edit_input.h` 仅接受当前试调的 UI 线程事件，不注册全局快捷键。`editor.h` 仅用于主机模拟；`tests/test_lcdcal.c` 检查重复进入不叠加变换、取消恢复已确认值、切换模拟亮度基线前恢复原值、外部变化拒写和恢复失败闭锁。它不接管实时取景或照片回放。
- **此前的预览版**：2026-12-29 已写入实机 SD 卡（内嵌版，包 `1EC3B46242E2759A`），23 项回读一致。尚需确认机身启动、菜单、取景显示、亮度切换、休眠和 HDMI。整屏校色仍需独立证明 FX30 后屏读写接口、原始基线、可逆恢复及输出隔离；不使用 A6700 地址或亮度表。

## FX30 6.01 原厂显示路径（只读）

在仓库根目录运行 `python -B pilot/tools/lcd_read_sdb.py --scene live-0 --curves`，使用现有 `SDB_TOKEN` 环境变量。默认仅输出 JSON 摘要，不写文件；`--scene` 只是操作员标记，`--curves` 显示原顺序的三组 49 点数据。使用 `python -B -m unittest pilot.tools.tests.test_lcd_read_sdb` 跑离线模拟。采样必须保持画面稳定；录制状态前后为 STBY 并不能区分回放和取景。工具校验指定 AP/CP 代码段与分发表、appFw 基址、两次读回和已知路径；不访问硬件寄存器，也不发送按键。

| 原厂条件 | 通道 0 标志 | extra | 源数据 |
|---|---|---|---|
| A8 仅机身、亮度 0 | 1,1 | 0 | A |
| H1 仅外屏、亮度 0 | 0,0 | 0 | A |
| H2 → H3 → H4 双屏、手动 0 → +2 → 0 | 1,1 | 2 | A → B → A |
| H5 拔线、亮度 0 | 1,1 | 2 | A |
| 后续工具复核，未重新确认画面场景 | 1,1 | 0 | A |

- M1/M2、M3/M4、M5/M6 对照了菜单、取景和单张照片回放的 +2 与 0；A1–A5 是菜单内读数，不能算取景。晴朗天气为单独模式，不能把保留的手动索引当成当前亮度。
- 当前样机 A/B 的 `source_digest` 前缀分别为 `895ffce287dc`、`d73f026ebf44`。哈希包含状态、标志、矩阵及曲线间隙，不含路由和新采集的辅助参数；不是通用出厂基线。H3 外屏肉眼未见变化，不证明自定义调整隔离。`extra` 没有可靠的热插拔语义，不能用作 HDMI 判断或写入许可。
- 本机验证了默认分支读取 9 个矩阵系数、另一路 9 个半字和 3 个字节、三组曲线（每组跨度 `0x70`）。通道 0 映射到输出 1；静态分析显示输出 1 的矩阵与曲线回调使用 11 位字段，实机对应代码和表项摘要匹配。尚未验证这些值实际生效时序、RGB 顺序或与相片、视频、HDMI 的隔离。
- `editor.h` 的 `lcd_pause` / `lcd_resume` 只用于模拟：已知切换前恢复，按同一代次和另行确认的新原厂基线重新计算，只保留已确认的调节量。草稿、旧曲线和开机状态不重放。基线不符不写，尝试应用后不可重复，恢复失败闭锁。这不代表已接入真机休眠事件。

### 2026-12-29 · 取景与单张回看的验证范围

- `python -B pilot/tools/lcd_read_sdb.py --screens --curves` 只读检查原厂页面表、成对的 presenter/controller 工厂、类型与代码摘要。用两处独立重定位核对基址，不跟随 MenuUI 替换的页面表指针。实机确认登记 `0x00`（取景）、`0x20/0x23/0x25`（三个 still 页面）。**不代表正在显示其中一页**。冻结 SDK 的 LCD 更新回调只涉及取景，缓存的 presenter 也能被主动刷新，不能据此推断前台或回放。
- `python -B pilot/tools/lcd_read_sdb.py --view-only` 只读 AP，当前版校验 19 个页面模型及 7 个显示相关描述符并比较两轮场景采样；`--view` 则在两轮之间采样 CP，任一模型不稳即丢弃。`ap_view.candidate` 是场景线索，不是前台指针、物理输出隔离或允许写入的依据。`--scene` 仍为手工标记。

下表为历史 `candidate` 读数，未采集新增的顶层双值和灭屏标志。FX30 6.01，机内屏、手动亮度 0，AP `display_output=1`、`hdmi_connect_state=0`。各场景采样前后 AP 读数一致，两个源表摘要跨场景不变。场景标签只用于记录，不参与判断。

| 操作 | 布局前五项 | system_mode | playback_status | screen_type_menu_open | CP extra | 只读判断 |
|---|---|---:|---:|---:|---:|---|
| 照片取景 | 0,3,0,1,1 | 2 | 0 | 0 | 0 | `live_still` |
| P1 单张回看 | 2,3,1,0,2 | 4 | 1 | 1 | 0 | `single_photo` |
| P2 缩略图索引 | 2,3,1,0,2 | 4 | 2 | 1 | 0 | `unknown`，排除 |
| P3 从照片取景进入原厂 MENU | 3,3,1,0,3 | 2 | 0 | 2 | 0 | `unknown`，排除 |
| P4 视频取景，未录像 | 0,3,0,1,1 | 3 | 0 | 0 | 2 | `live_movie` |

- P1 与照片取景有 7 个 AP 字段不同，P2 相对 P1 仅 `playback_status` 改变，P3 的 `screen_type_exclusion=1`。P4 相对照片取景仅 `system_mode` 改变，CP 的 `extra=2` 不能代表 HDMI 已连接。未测试录像中、所有回放子页或实际面板效果。
- 原厂编号表中 `playback_status=1` 是单张、`2` 是索引，并非 `VAL_*` 字符串排列顺序。多种页面共享布局，不单凭布局判定照片。HDMI 连接、强制输出、切换中、自动回看或未知组合均不作为候选。
- 本次机内屏活动、手动亮度 0 的 `source_digest` 前缀为 `196ee7abdbde`，与此前 A 不同，不能据此断定颜色改变。新增 `calibration_digest` 仅覆盖小端 9 个矩阵系数和连续的 3×49 个采样值，本次为 `aa7193b1f1a8`。这两项都不是面板实际输出回执。
- `panel_session.h` **仅用于主机模拟**。`tests/test_lcdcal_recovery.c` 用本次只读数据经标准输入复测：假定 RGB 顺序时，红 +6 使首个系数从 512 到 573，比较原色及超时退出均恢复 512，其他系数与 147 个曲线值逐项一致。测试覆盖四种模拟页面、双缓冲代次、过期/破损请求、读回不一致、切页恢复、失去输出归属及恢复失败后禁止写入。常规及 ASan/UBSan 通过。样机表未写入仓库。
- 前台页面、独立 LCD 输出和亮度代次是模拟输入。尚无经验证的真机输出读回/恢复接口；未向 AP、CP 或面板下发自定义变换。原厂亮度对照不能替代自定义色彩的 HDMI 与成片隔离验证。

### FX30 6.01 原厂输出调度回放（离线，非机身功能）

- AP `0x2DE8550` 是通用 `send_no_wait_i`，不是 MonitorLut 接口。`0x2DEBF4C` 的 `vdf_disp_set_monitor_lut` 生成 10 字节请求，五个选项依次映射 `1/2/4/3/0`，不能直接上传 3×49 曲线。`0x2DEBB54` 的 PanelColor 对 `uint8_t(value-1)` 比较 15，允许 1–16；不把默认值或发送成功当作面板读回。CP 的命令类型信息在对应虚表之后，不能用下一个类型的函数指针推定消息协议。
- CP `0x4FB230` 的默认分支将三组曲线、辅助项和矩阵分别放到 `SP+0x14/0x13c/0x154`。`fx30_output.h` 只接受一份刚生成的临时副本，逐项匹配原值、辅助项和路由后才替换矩阵与曲线。旧代次、输出不明、录像、HDMI 或前像不匹配均不动副本。不同亮度需要独立基线；不写源表、不写刷新标志。
- `lcd_read_sdb.py --view` 增加 `refresh` 双采样。`0xB0F12C` 调用前检查事件 `0x11` 和活动通道；`0xB2D0CE` 调用前要求待刷新字为 1，后续处理结束才清零。`0xB2D1DA` 可见 `extra` 改变时置位。当前照片取景样本 `gate=1, event=0, pending=0`；两个瞬时读数不能证明刷新频率、实际完成或独占 LCD。不能依赖每帧重推来保证退出恢复。
- `lcd_cp_replay.py` 校验 stock 或本次 `project-uipc` CP 整文件哈希和 LCD 代码窗口摘要，在 Unicorn 中执行原厂三个取数调用、独立编译的 Thumb 过滤器和原厂三个分发调用。只映射模拟寄存器页，检查输出 1 的 168 次写、输出 0 空回调、重复调整、模拟 HDMI/视频拒绝，及下一次原厂调度后 4096 字节逐字节恢复。**不执行完整刷新流程，不验证调度何时发生**。前台、独占、代次和回看场景是测试输入，未证明真机 HDMI、照片和视频隔离。未把测试入口接到 DSO、CP 或刷写流程。

在仓库根目录运行；需要 Python Unicorn 2、主机 GCC 和 Clang/LLD（Windows 下使用 WSL Ubuntu 编译 Thumb）。传 `--analysis` 时还校验 manifest 对应镜像、两份 TSV 哈希、SQLite 的 Thumb 目标和十一个调用点机器码（三处调度、两处刷新调用、三取数、三分发）。默认使用合成基线，可加 `--profile lcd_a.json` 或 `--params 2 -1 3 -2 3 1 -1 -1`。末条需要已配置 SDB 认证，仅通过管道传递只读样本。

```powershell
$root = 'pilot/local'
$cp = "$root/firmware/device/fx30_601/files/cp/cpapp-b.bin"
.\.venv\Scripts\python.exe -B pilot/tools/lcd_cp_replay.py $cp --analysis "$root/analysis/cp/fx30_601" --params 2 -1 3 -2 3 1 -1 -1
.\.venv\Scripts\python.exe -B pilot/tools/lcd_cp_replay.py $cp
python -B pilot/tools/lcd_read_sdb.py --view --curves | .\.venv\Scripts\python.exe -B pilot/tools/lcd_cp_replay.py $cp --snapshot
```

实测取景样本 `aa7193b1f1a8…` 在离线回放中：红 +1 首系数 512 → 522 → 512，仅变动 1/156 项；上述八项组合首系数 512 → 586 → 512，变动 144/156 项。尚需验证真实输出归属、即时刷新和故障恢复，不能把离线还原等同于真机回滚。

上游 Himpq 和 Pilot contributors 的变换和参考色卡保留原声明，见 [GPL-3.0-only](../nonvideo/LICENSE) 和 [致谢](../nonvideo/NOTICE.md)。
