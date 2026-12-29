# FX30 6.01｜Pilot 非视频功能移植计划

> 2026-12-29 · 已开始本地实施，未上机。按阶段执行，每阶段独立构建、验收和回退。勾选表示有对应证据，不表示所有场景均已通过。

**目标**：覆盖 Himpq/Pilot 的非视频功能差距，重点是完整 Canvas、SigmaUI、后屏校色和可扩展构图。已有能力保留，原厂同等能力不重复解锁。

**架构决定：Canvas 承载现有 Monitor，作为其唯一显示层。** 保留 `pilot_monitor.so` 的采样、计算、菜单和配置，不再让 MenuUI 直接画示波器，也不同时启动上游 Canvas 自带的另一套示波器。MenuUI 保留原厂入口、管理和恢复能力；Grid、SigmaUI 与 Monitor 共用 Canvas。LCDCal 独立管理后屏色彩，不用滤色叠层代替校色。

**技术与依据**：Pilot ABI 2、C、Python、WSL AArch64。参照 [安装完整性](../../15-install-integrity.md)、[验收索引](../../13-tested-content-index.md)、[版本验证](../../14-version-validation.md)、[设备菜单](../../../pilot/docs/menu-v3.md)、[监看记录](../../../pilot/docs/monitor-precapture.md)、[实际打包清单](../../../pilot/modules/build-sync.sh)。

**本地进度**：[分项证据、使用方法、包摘要与阻断点](../../../pilot/docs/nonvideo-matrix.md)。1A 保留独立对照件。1B、Grid 与 SigmaUI 为隔离实验构建，未跨过真机交付门槛。LCDCal、合成提供离线工具；其余无设备证据的功能只验证本地策略。以下含真机或未完成子项的复合条目保持未勾选。

## 范围与基线

- 主仓 `2afe9d7` + 现有未提交改动；安装锁 `pilot/upstream@827b900`。功能对照快照 [Himpq/Pilot @ cb931dc](https://github.com/Himpq/Pilot/tree/cb931dc0f38ce0fec2927c604872526cc216036c)，包含 `lcdcal`。仅作参考，不切换子模块，不替换当前 DSO 或安装哈希。设备菜单另用冻结 SDK；实施前记录实际 SDK 提交/摘要，不能把它和安装锁混用。
- 只在 `pilot/` 线开发。**排除** `6k`、`video_modes`、Open Gate、超采、编码、码率、视频预录、SSD 外录及录像管线。现有 `videomodel` / `playback` 不改；测试录制是为了确认不干扰原厂功能。反挤压由原厂提供，不新建模块。
- 不重做原厂反挤压、快门角度、灵活曝光、Cine EI / 快速、FTP，不照搬机械防尘帘或 EVF。已有 RAW/ADC14、风扇、连拍、卡速限制、SDB、温度、Looks 和四种示波保留。`sample` 只作 ABI 测试。社区预拍不算上游正式模块；本地照片预拍仅做快门事件共存回归。
- 复用代码逐文件保留 Himpq 及 Pilot contributors、原研究者、SPDX、LICENSE 和 NOTICE。按上游各目录实际许可归档；核心/SDK 与自带 MIT 许可的模块分开记录。不得把 A6700 地址、按键编号或显示参数当成 FX30 结论。
- **状态分级**：来源核对 → 主机测试 → FX30 构建 → 真机只读证据 → 功能与恢复验收。无硬件证据则停在上一层，在菜单显示不可用及原因，不用模拟结果冒充真机成功。

## 交付顺序

| 批次 | 独立交付 | 前置条件 | 进入下一阶段的证据 |
|---|---|---|---|
| 0 | 兼容清单、原机对照、回退包清单 | 现有工作区 | 已能复现原 MenuUI + Monitor |
| 1A | Canvas 接管现有 Monitor 的显示 | 0 | 唯一采样源、唯一显示路径，四种示波真机对照通过 |
| 1B | Canvas 通用绘图、输入和交互 | 1A | 可拖动、清屏、重绑；原厂输入不退化 |
| 2 | Grid 构图增强 | 1B | 裁切位置可测，能与示波共存 |
| 3 | SigmaUI 快捷/全屏/回放 | 1B | 开关后原厂按键、HUD、焦点恢复 |
| 4 | LCDCal 后屏校色 | 0 可开始只读取证，交互依赖 1B | 确认只影响 LCD，随时可恢复 |
| 5 | 照片 LUT、SD 滤镜、计算摄影 | 1B；计算摄影还需照片源 | 有实际成片、还原对照 |
| 6 | 手持辅助、识别、分享、显示增强、AI WB | 各自硬件条件；分享依赖 3 | 分项独立验收，缺依赖项明确阻断 |
| 7 | 新版框架能力与整体验收 | 0 起做差异审查，升级独立审批 | 旧卡可恢复，默认包无隐式写入 |

**交付顺序**：先发仅迁移显示的对照包（MenuUI → Canvas → Monitor），不加 Grid、SigmaUI 或新示波功能。通过 1A 后再扩展 Canvas、加入 Grid，随后加入 SigmaUI。校色单独发测试包。依赖缺失只暂停相关模块，不影响原厂入口和无关功能。

## 0 · 固定基线和兼容性

涉及 `pilot/docs/fx30-porting-plans.md`、`pilot/docs/monitor-precapture.md`、`pilot/modules/build-sync.sh`、`pilot/tools/build-device-menu.sh`、`pilot/modules/tests/run.sh`。实现与原拟定目录的差异以核对表为准。

- [x] 在 `pilot/docs/nonvideo-matrix.md` 逐项记录上游目录、版本、依赖、许可、FX30 证据、替代方案、故障恢复。以 `cb931dc` 实际导出接口为准；对比冻结 SDK 的结构大小、版本、回调和菜单注册接口，列出必须适配而不能直接换头文件的项。
- [ ] 记录原厂与现有卡包的 SHA-256、配置和模块顺序。保留 `76B84695DAE24472` 的 Monitor 目视记录作为历史对照，重新确认当前卡包版本；不得直接覆盖在用卡或个人 SDB 配置。
- [ ] 先跑未改动的 host 测试，分开记录环境问题与已有失败。冻结基线后每批先加失败用例，再最小实现，再回归；每个新增 `test_*.c` 必须接入 `pilot/modules/tests/run.sh`。

```sh
git status --short
git -C pilot/upstream rev-parse HEAD
git -C pilot/upstream diff --stat 827b900..cb931dc -- modules sdk patch targets/fx30
bash pilot/modules/tests/run.sh
python -m unittest discover -s tools -p 'test_*.py'
```

## 1A · 先让 Canvas 承载现有 Monitor

**第一包只换显示通道。** 保持 `03 监看工具` 的示波模式、曲线、数据源和用户配置不变。不新增第二个 Scope 菜单，不更换 FX30 的 OPD 算法，不要求启用 SigmaUI。

```text
MenuUI ── 原厂取景宿主、生命周期、菜单操作 ──→ Canvas
Monitor ── OPD 采样 → 曲线与示波计算 → RGBA4444 面板 ──→ Canvas 专属示波图层 → LCD
Monitor ←── 可见性、已消费帧反馈、失效通知 ──────────── Canvas
```

| 模块 | 保留或新增的职责 | 不再承担的职责 |
|---|---|---|
| `pilot_menu_ui.so` | 菜单入口、选项注册、向 Canvas 提供已验证的取景宿主和生命周期事件 | 不创建 OPD 私有 Sprite，不直接提交示波像素 |
| `pilot_monitor.so` | 唯一 OPD 采样者；保留已有四种示波、Rec.709 / S-Log3、快照和数据有效性判断 | 不直接操作 LCD、原厂控件或帧回调 |
| `pilot_canvas.so` | 管理示波图层、位置、缩放、裁剪、可见性、UI 线程提交和显示反馈 | 不再单独读取 OPD，不运行第二套示波线程或注册重复菜单 |

2026-12-29 本地进度：[显示迁移与验收边界](../../../pilot/docs/monitor-precapture.md)；[06 机身温度](../../../pilot/docs/menu-v3.md) 同步接入。1A 只提供专属图层 ABI，不宣称已完成 1B。新包未部署，生命周期和真机验收仍待确认。

- [x] **先固化对照。** 在 `pilot/modules/tests/test_monitor_canvas.c` 用固定 OPD 样本对照旧 Monitor 的四种模式 × 两条曲线，比较提交前像素和透明通道。另测 Off、无效样本、原有位置和大小。保留 `test_monitor.c`、`test_monitor_live.c` 的采样与状态断言；将 `test_menu_opd.c` 的宿主重绑和清屏用例迁到 Canvas，不能靠删除旧断言通过测试。
- [x] **迁移显示接口。** 在 `pilot/modules/monitor/opd_adapter.inc` 将旧的 `pilot_fx30_opd_panel_v1` 调用改为申请、提交、清除和释放 Canvas 图层，对照上游 `pilot_shared_canvas_v1` / `pilot_shared_canvas_ext_v1` 的真实签名。保留 `monitor.h` 约定的 336×180、直通透明度 RGBA4444（R 为高四位），提交时复制或双缓冲，不能异步持有调用方可复用的像素指针。先复现旧 LCD 可见区域，再开放缩放与拖动。
- [x] **迁移帧反馈。** 在 `pilot/modules/monitor/opd_live.inc` 用 Canvas 的本图层实际显示反馈替代 `pilot_fx30_opd_tick_v1`。首次开启允许一次有效初帧以启动刷新；后续保持至少 125 ms 间隔且必须有新 LCD 消费反馈。队列接收成功、其他图层重绘或旧代次回调不算反馈。UI 线程不做 CP 读取，工作线程不直接访问 LCD 对象。
- [x] **单一接入点。** 从 `pilot/tools/menu_opd.inc` 提取已验证的 FX30 宿主绑定、帧通知和失效处理到 Canvas 适配层；在 `pilot/tools/build-device-menu.sh`、`pilot/tools/menu_v3.py` 核对新包不再装入旧 OPD 直绘路径。旧实现仅保留在配套回退包，不作为运行时备用绘制器。
- [ ] **图层生命周期。** Off、缺 Canvas、接口版本不符、图层被占、控件销毁或休眠时停止连续采样、作废在途帧，只清理自己的图层。重新进入取景后先确认有效宿主并取得新图层，再用新样本恢复。不可用时在原菜单明确提示原因，不阻塞菜单，不偷偷改回直绘。
- [ ] **打包与验收。** 在 `pilot/modules/monitor/module.json` 和 `pilot/modules/build-sync.sh` 声明依赖及加载顺序，构建时拒绝新 Monitor 搭配旧 MenuUI 直绘或缺少 Canvas 的组合。核对实际加载清单和动态符号。固定场景对照旧包与新包，退出菜单后遮挡/移开镜头，四种示波均需随明暗持续变化；核对 Off 无残影、反复切换不叠画、无反馈不持续采样、重绑不出现旧帧。只有日志提交成功不算目视通过。
- [ ] **失败回退。** 若新包不满足上述条件，停止加功能；关机后按备份清单整组恢复旧 MenuUI、Monitor、配置和模块清单，移除本批新增的 Canvas 加载项。不得混装两个版本。先重验旧包显示再继续排查。

## 1B · 补齐 Canvas 通用绘图与交互

在 1A 的 `pilot/modules/pilot_canvas/` 上扩展，新增 `pilot/modules/tests/test_canvas_fx30.c`、`test_canvas_input.c`。对照上游 `modules/pilot_canvas/pilot_canvas.h`、`canvas_target.c`、`canvas_layout.h`。

- [ ] 对上游头文件逐个列出公开符号、签名和版本。以 `pilot_canvas_attach_v2`、`pilot_canvas_run_on_ui_v1`、`pilot_shared_canvas_v1`、`pilot_shared_canvas_ext_v1` 为主，检查旧接口兼容性。用独立消费者编译和动态解析测试，不以同名空实现通过。
- [ ] 在 FX30 上确认可见取景矩形、缩放、旋转、LCD 重建和 UI 线程。实现矩形、线、网格、文字、图表、RGBA4444、批量提交、局部刷新、多文字槽及共享图层的创建、更新、销毁。无效句柄、无空闲层、越界和迟到回调不得碰原厂控件。
- [ ] **单一显示和输入所有者**：沿用当前已实测 LCD 接入点，禁止两个模块各自注册同一个回调。优先级为原厂安全对话框 / 快门与电源 > 当前编辑器 > SigmaUI > 示波触控 > 构图。仅在控件有效且确实处理事件时消费输入；重绑前释放旧对象，按代次丢弃旧帧。
- [ ] 围绕同一个 Monitor 图层扩展功能。Monitor 负责 Luma、Parade、RGB Wave、RGB Hist、Rec.709、S-Log3 和经验证的 WB 校准；Canvas 负责触摸切换、长按拖动、布局保存和 DISP 虚拟页。焦距、半按对焦距离作为独立叠加项。无法验证的镜头数据应显示不可用；不要把 OPD 称为逐像素视频波形。
- [ ] 测试：两层均占用时第三方申请失败不覆盖；Off 释放后可再次申请；LCD 重建旧回调无效；连续开关 100 次无句柄增长。真机验证菜单退出后四种示波持续变化、触控不影响点按对焦、半按松开清除距离、休眠后无幽灵图层。上游实验伪色仅在有可信像素源后单列，不用 OPD 伪造。

## 2 · Grid：保留上游七种构图，扩展为组合预设

拟建 `pilot/modules/grid/{geometry.h,profiles.c,pilot_grid.c,module.json,build.sh}`、`pilot/modules/tests/test_grid.c`。不改原厂网格、画幅设置、文件尺寸或成片。菜单：**03 监看工具 → 构图辅助**。

- [x] **后续调整**：机身选择器去除原厂基础参考线、中心及安全区单项；以下为离线算法和 G1 预设兼容记录。
- [x] 先复刻 Off、三分、黄金分割、三分加对角、1:1、2.35:1、2.39:1 和中心十字；保留 25/50/75/100% 透明度选项。原厂已有项可单独关闭，不强行修改原厂设置。
- [x] 将预设拆成 **参考线 + 比例框 + 遮幅 + 安全区 + 中心标记**。增加黄金螺旋四向翻转、水平/垂直对称线、可选行列网格，支持实线/虚线、颜色、线宽、透明度和遮幅浓度独立设置。黄金螺旋是扩展，不冒充上游现有功能。
- [x] 比例框提供 3:2、4:3、1:1、5:4、4:5、16:9、9:16、1.85:1、2:1、2.35:1、2.39:1 及自定义正整数宽高比。支持双比例框、90%/80% 安全区、可调中心偏移及横竖构图。位置以实际图像视口计算，不按 LCD 全屏硬编码。视口未知则暂隐。
- [ ] 提供 A/B/C 三组可命名预设、一键显示/隐藏、恢复默认、SD 配置版本和损坏回退。只在用户保存时写配置。Monitor 和 Grid 各用自己的图层；共享层不足时先挂起构图并释放其图层，SigmaUI 退出后按原预设恢复，不抢占或清空示波图层；无图形变化不重复画整屏。
- [x] 几何测试先锁定坐标约定：左上为原点，矩形为 `(x,y,w,h)`，居中时奇数余量放右/下。验证旋转、偏移钳制、极端比例、零分母和裁剪。可用以下主机参考计算对照 C 实现：

```python
def fit(view, a, b):
    x, y, w, h = view
    if min(w, h, a, b) <= 0:
        return None
    fw, fh = min(w, h*a//b), min(h, w*b//a)
    if not fw or not fh:
        return None
    return (x+(w-fw)//2, y+(h-fh)//2, fw, fh)

assert fit((0,60,640,360), 1,1) == (140,60,360,360)
assert fit((0,60,640,360), 9,16) == (219,60,202,360)
assert fit((12,8,600,400), 3,2) == (12,8,600,400)
assert fit((0,0,640,480), 1,0) is None
```

- [ ] 实机对照固定构图靶和原片，检查框边、中心、横竖方向与安全区；在 Still、普通 Movie 待机、原厂放大对焦、回放和原厂菜单切换时核实显示或让位。检查文件和干净 HDMI 不含叠层。

## 3 · SigmaUI：自绘快捷菜单、全屏页和回放工具

拟建 `pilot/modules/sigma_ui/`、`pilot/modules/tests/test_sigma_input.c`、`test_sigma_pages.c`；沿用 `pilot/tools/menu_v3.inc` 注册项以及上游 `sdk/pilot_sigma_ui.h`、`sdk/pilot_sigma_playback.h` 的公开契约。

- [ ] 保留现有九组入口、双语、焦点和返回逻辑。快捷层动态枚举模块、选项与状态；全屏层提供系统概览、模块开关、加载耗时、失败原因、滚动列表与选择弹层。明确区分当前已加载和下次启动配置；缺少新版核心数据时不虚构耗时。
- [ ] 接入回放工具注册、拨轮、方向键、触控、拖动、菜单关闭与焦点恢复。以已确认的 FX30 实键配置快捷键；默认先从 MenuUI 打开，验证后再提供长按 Fn。短按不丢失、不重复；半按快门、REC、电源均优先交还原厂。校色编辑中比较键不得触发分享。
- [ ] SD Benchmark 与 `cardspeed` 分开。只在空闲、明确选择目标卡且二次确认时使用限额临时文件。低空间、拔卡、录制开始、文件已存在即拒绝或中止，只清理由本次创建的文件。SDB 页只读状态，不显示凭据。
- [ ] 测试：短按/长按边界、连发、滑动与点击分流、缺模块、SDB 缺席、焦点恢复、回放无插件、测速中断和卡满。真机关闭后原厂 AF 框、HUD、触摸和拨轮恢复；保留不用 SigmaUI 的原厂菜单回退入口。

## 4 · LCDCal：独立后屏校色，不改照片或视频

对照 `cb931dc:modules/lcdcal/src/{calibration.h,editor.h,display_ap.h,display_cp.c,live.h}`。拟建 `pilot/modules/lcdcal/`、`pilot/modules/tests/test_lcdcal.c`、`test_lcdcal_recovery.c`。菜单：**05 回放与显示 → 后屏校色**。

- [ ] **先只读**：分别记录原厂取景、单张回放、参考卡、亮度变化、HDMI 接入、睡眠恢复的显示对象与读回。验证 LCD 专属路径、RGB 顺序、参数单位、范围、曲线方向及可信前像。只读 LCD 命令表不足以开放修改。不能证明独立于编码/HDMI 或无法恢复时，只交付离线编辑器与取证记录。
- [ ] 编辑器对齐上游八项：色温、色调、饱和度、对比度、Gamma、红、绿、蓝，步进范围 −7…+7。支持参考色卡、实时取景和回放照片作参考，按住比较原色、松开恢复预览；支持拨轮、单项调整、全部重置、取消与确认。映射 FX30 实键，不假定 C2 与 A6700 一致。
- [ ] 先用模拟面板测试全零恒等、单项正负、端点、曲线单调性、颜色通道分离、无效前像、重复确认、预览失败、读回不符和恢复失败。零调整须逐项还原原始值，不能用通用默认矩阵冒充原机基线。
- [ ] 预览前保存实际原值，读回确认后才能保存；取消、场景切换或超时须还原并复核。回滚未完成则停止后续写入并提示人工恢复。仅保存 SD 参数，重进编辑器可载入，开机不自动应用。不改出厂校准、PDT、Creative Look、LUT 或白平衡。
- [ ] 单独批准真机预览后才验收：固定光源和灰阶色卡，对照 LCD、HDMI、照片及原厂视频，核对校色只影响后屏。保存、取消、比较、关机、WBI、拔电后均检查。目视对比不宣称仪器校准精度。

## 5 · 照片、滤镜与计算摄影

每项独立构建，未通过照片对照不得放入默认包。照片设置走 **02 创意外观 / 04 照片功能**；不改视频 PPLUT 和视频曝光。

- [ ] **`pilot/modules/pplut_still/` → `test_pplut_still.c`**：复用相机已登记的 PPLUT1–4，照片输出和取景显示分开选择。先验 Still、未分配 LUT、切换到 Movie、RAW/RAW+JPEG、已有 Looks、冲突设置、回滚；无可用 LUT 不得写入。用同场景四组开关组合检查 JPEG、RAW 与取景差异，不能把屏幕变化当成成片成功。
- [ ] **`pilot/modules/looks/` → `test_looks_filters.c`**：保留现有四包，新增上游 `filters.json`、`unit01.bin`、`unit0d.bin`、`gamma.bin` 的只读导入及 Custom 5/6 分槽、自定义名称、热切换。先验证格式和 FX30 数据布局；错长度、越界路径、损坏或中途拔卡均保留原状态。与 PPLUT 冲突时只准一个控制源，不能静默叠加。
- [ ] **`pilot/modules/comp_photo/` → `test_still_source.c`**：先验证待机、半按、全按、取消、主图来源、帧序号、分辨率、存储和热状态。不能把 OPD、预览图或缩略图当成主图。与预拍、连拍、RAW 联动建立互斥条件，不能自动改用户拍摄设置。
- [ ] **`test_comp_photo.c`**：先用合成帧验证平均、最大、最小、正片叠底、滤色、溢出、丢帧、运动重影和内存上限。分批交付三脚架 Live ND（4/8/16/32 张）、手持对齐 ND、车轨/星轨、多重曝光及叠影预览、HDR。每种模式单独记录样片、退出、卡满和失败恢复。上游基于 JPEG 或 RAW+JPEG，纯 RAW 不开放；不能将本地 RAW 支持推断为合成支持。
- [ ] **Live Comp 独立实验**：先复现上游保留帧计数异常，核对收到、保留、丢弃、写出各计数。无有效帧禁止报告成功。能稳定停止、保存、继续普通拍照后才解除实验标记。

## 6 · 其他非视频功能

- [ ] **`pilot/modules/handheld_assist/` → `test_handheld.c`**：只读确认 FX30 稳定器遥测的单位、方向、零点、更新频率及失效标志。Canvas 显示阻尼框、绿黄红范围、慢快门自动显隐；静置、手动晃动、镜头切换、数据冻结都要测。缺数据则隐藏，不改变防抖控制。
- [ ] **`pilot/modules/auto_recog/` → `test_recog.c`**：先核对本机可选主体，优先人、动物、鸟；支持可选集合、触发条件、锁定暂停、切换间隔与还原。先模拟识别事件，再验收实际 AF；无证据不得显示额外类别，不把循环轮询称为识别成功。只做照片侧。
- [ ] **`pilot/modules/pilot_share/` → `test_share.c`**：依赖 SigmaUI 回放工具，验证 FX30 传输接口与手机兼容性。限用户选中的照片、明确选定接收设备并确认发送，默认关闭发现；与 SDB/FTP 冲突时拒绝启动。验证取消、断网、换片、重复确认、会话结束后的网络恢复，不能静默上传。
- **取消 `desqueeze`**：以 Sony FX30 设备帮助为准，移除本地重复倍率/裁幅预览，不加机身入口。原厂范围与构图兼容规则见 [Menu Layout](../../../pilot/modules/menu_layout/README.md#原厂功能边界)。
- [ ] **`pilot/modules/ai_wb/` → `test_ai_wb.c`**：上游仅公开集成框架，缺私有后端和 SDK。先记录依赖与离线输入/输出契约，测试无后端、错误尺寸、超时、越界时保持原厂 AWB。没有可授权且能在 FX30 验证的后端，不发布空开关、不声称已移植 AI 推理。

## 7 · 框架差异、打包与恢复

- [ ] **核心单列**：`pilot/docs/nonvideo-matrix.md` 对照 `patch/`、`sdk/` 与 `patch/targets/pilot_target.h`。评估模块初始化失败隔离、崩溃熔断、日志缓冲与 1 MiB 裁剪、模块启动计时、配置管理、Hardware / NPU SDK。测试单模块失败后其余仍可用、崩溃循环可以恢复、坏配置不造成反复加载。新版能力若需要换 DSO，另列升级审查，不夹带进 SD 模块包。
- [ ] **机型依赖**：方向下键开机安全模式、卡槽切换/挂载唤醒、热插拔分别验证 FX30 目标和冷/暖启动。默认不启用写入机内存储的模块缓存。无法验证的目标禁用，不回落到 A6700；不改本仓刷写护栏或扩大远程调试权限。
- [ ] **接入**：`pilot/modules/build-sync.sh`、`pilot/modules/common/build.sh`、`pilot/tools/build-device-menu.sh`、`pilot/tools/menu_v3.py`、`pilot/tools/menu_v3.inc`。按现有逻辑为新增模块分别提供默认关闭的构建开关和 `module.json`；生成对应模块配置、清单和 SHA256SUMS。加载顺序：MenuUI → Canvas → Monitor → Grid → SigmaUI → Share；可选消费者未启用时跳过，不改变依赖次序。无 Canvas 仍能从原厂入口管理模块；缺依赖只禁用具体功能。
- [x] **构建**：独立 WSL ext4 输出，匹配冻结 SDK、FX30 sysroot，实验包与正式包分离。核对 AArch64、GLIBC 不高于 2.17、无 TEXTREL、FX30 marker、动态符号、依赖顺序、发布文件数和哈希。检查空卡包不含个人设置或凭据。以下为实施阶段基线复验，须先设置实际 SDK 和 sysroot，不能以默认包通过代替各实验选项构建：

```sh
set -euo pipefail
: "${PILOT_SDK:?}" "${PILOT_A6700_SYSROOT:?FX30 sysroot required}"
export PILOT_SD_OUT=$(mktemp -d /tmp/fx30-pilot-check.XXXXXXXX)
bash pilot/modules/tests/run.sh
PILOT_MONITOR_LAB=1 bash pilot/modules/build-sync.sh
for so in "$PILOT_SD_OUT"/*.so; do
  readelf -h "$so" | grep AArch64
  readelf --dyn-syms -W "$so" | grep 'pilot_module_model_fx30$'
  readelf -V "$so" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1 || true
  if readelf -d "$so" | grep -q TEXTREL; then exit 1; fi
done
(cd "$PILOT_SD_OUT" && sha256sum -c SHA256SUMS)
```

- [ ] **集成验收**：原厂 → 现有包 → 单模块 → 组合包 → 还原原包，记录机型、固件、包摘要、配置、照片格式和工作状态。先在无 Grid 和 SigmaUI 时核对 Canvas 单独承载 Monitor，再测试构图 + 示波、呼出/退出 SigmaUI、回放校色与分享互斥、半按/全按和原厂录制不受干扰。连续 30 分钟及至少 100 次开关记录延迟、资源增长、残影和异常；重测待机唤醒、WBI 暖启动、拔电冷启动。模拟器只证明菜单与渲染逻辑，CP、色彩、对焦、传输和成片须真机验证。若安排 QEMU，执行仓库规定的 WSL 重启流程，先确认无其他工作受影响。
- [ ] **回退**：先停止功能、取消预览并读回，确认无写入再关机。按原包清单恢复 SO、菜单、配置和清单，保留个人文件。读回不符时停止自动操作、保留日志并人工处理。只恢复本次功能拥有的状态，不重放未知设置；不引入后台盲写。更新 `pilot/modules/README.md`、`pilot/docs/menu-v3.md`、`docs/13-tested-content-index.md` 和 `docs/14-version-validation.md`，分别列出通过、失败、未测和依赖阻断。

## 决策边界

本计划只授权规划，不代表已批准上机。后续先做主机测试与离线构建；更换 SD、启用后屏写入、发送照片、启动测速、更新安装锁或刷写固件须分别确认。对缺少 FX30 接口证据的模块，交付可复现的阻断原因，不以整个上游目录能编译作为完成标准。
