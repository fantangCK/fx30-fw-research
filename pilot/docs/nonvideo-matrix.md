# FX30 6.01 · Pilot 非视频功能核对表（2026-12-29）

**独立本地试验**：[LCDCal 0.7.0-live-lab](../modules/lcdcal/live-lab.md) 新增照片取景、视频待机、单张回看三场景只读采样及八参数试算。写入仅限照片取景后屏红增益 3 秒试用；已核对全量符号库并跑实编 DSO、原厂 AP 与 CP 片段模拟；不在整卡构建中，未上机。以下普通版记录的只读边界不变。

**后续更新**：[SDB 部署 A021B824F2FADA7A](menu-v3.md) 已验证菜单、Canvas、Monitor、Grid、Checks 和布局模块加载，未部署 SigmaUI。下文为此前本地阶段的记录。

本轮是**本地开发**。未接相机、未读取或改动现用卡、未启 QEMU、未部署。主仓 `2afe9d7` 加已有未提交修改；安装上游保持 `827b900199ba74097aa2d82a7f40c52d79c9abd2`。Himpq/Pilot `cb931dc` 只是功能参考，不是刷写来源。没有换 AP、CP、框架 DSO、安装哈希或视频实现。旧 `76B84695DAE24472` 目视记录不覆盖本轮。

## 先在电脑使用

在仓库根目录运行（本机使用系统 Python、GCC、Tk、Pillow 和 NumPy；不是精简 `.venv`）：

```powershell
python pilot/tools/nonvideo_editor.py
python pilot/tools/nonvideo_editor.py photo.jpg --preview proof.png
python pilot/tools/nonvideo_photo.py stack nd 01.jpg 02.jpg 03.jpg 04.jpg -o nd.png
python pilot/tools/nonvideo_photo.py filters .\presets --custom5 FL2 --custom6 Off
python -m unittest pilot.tools.tests.test_nonvideo
```

- 编辑器调用同一份 C 构图算法和上游 LCDCal 色彩变换，不需要相机 SDK。参考卡或打开照片 → 滚轮/滑杆调整 → 按住空格比较 → 取消或确认另存 JSON。预览为屏幕模拟，不是校准文件。原厂反挤压不重复开发，编辑器使用输入图像的原比例。`--preview` 输出固定示范构图，不加载机身设置。
- Monitor 页复用现有 `pilot_meter_scope` 和 `opd_panel`，载入独立 OPD 样本后点按切换四种模式，长按 500 ms 拖动，支持 50–200% 缩放、两条曲线、DISP 显隐、位置另存。`44×30` 原始样本长 10560 B；只有明确选择“带尾部 bank”才将 11264 B 的 FX30 历史记录按前 10560 B 解释。背景和测光来源分离，不以照片伪造 OPD；离线手势不代表已接管机身按键。
- 构图页勾选显示，调整后先“记住此组”，另存三组为一个 `grid.bin`。版本 `G1`，102 字节，三个 1–15 字符可打印 ASCII 名、每组 17 字节参数及全表 CRC8。实验模块使用 `pilot_grid` 自己的文件命名空间，开机不自动启用。保存后验证读回，失败不替换内存预设；不能保证介质断电原子性，损坏时重载默认，不自动覆盖坏文件。
- `stack` 只处理显式传入且尺寸一致的 JPEG，输出新 PNG。`average/max/min/multiply/screen/ghost`、`trails/live-comp`（最大值）、`nd/handheld`（4/8/16/32 张）及 `fusion`（中间调加权曝光融合，不是 RAW HDR）。手持为缩图相位相关整数平移，弱纹理或大偏移拒绝；不纠正旋转、前景运动或重影。按顺序逐张解码、分条混合，最多 128 张、每张 3200 万像素，并做内存预算、空间、重复路径、取消和非覆盖检查。输入来自用户选择，不能凭 JPEG 扩展名证明属于机内主图。
- `filters` 仅读取本地副本。按 `modules/utils/util_fl23.c`、`fl23_tables.h` 检查 `filters.json`，数组或旧 `custom5/custom6`，含 Off/FL2/FL3 总共 16 槽。每项至少一个 `unit01`、`unit0d`、`gamma`，分别 8192、28672、2304 字节；拒绝相对越界、重复键、错长度，全部通过才替换本地目录和两个选择。不保证同长度数据内容正确，不向机身写入。

## 能力和阻断点

| 上游 `modules/` 或 SDK | 已落地的实现与证据 | 还不能做什么 |
|---|---|---|
| `pilot_canvas` 0.5.0-fn60.1.cjk.3，A6700 | 本地 `pilot_canvas/` 0.2，两个共享槽，Monitor 固定申请槽 0，通用使用者优先槽 1。单 MenuUI presenter，代次、重绑、超时、脏区、100 次申请释放和独立动态消费者测试。 | 每槽最多 494 个合并矩形，复杂对角、螺旋、文字或整屏像素可能超限，整次拒绝，不截帧；非原生纹理后端。未证实 FX30 实际图像视口、触摸、DISP 页、布局持久化、焦距或半按距离数据。 |
| 现有 `monitor`、`checks` | OPD 44×30、四种 × 两曲线、125 ms 和消费反馈门控不变。默认位置 `(22,284,170,94)`；增加带句柄的位置和 50–200% 缩放入口。03 CMOS、06 机身温度分开。 | 不引入第二组示波；位置接口无实键绑定。`CAB ~` 是估值，`BOX raw` 是原码。尚无本轮真机温度对照、WB 校准或持续可见性结论。 |
| `grid` 0.2.0（本地） | 主屏六项：显示范围、参考线、画幅与遮幅、线条样式、预设与微调、显示状态。手动屏幕 16:9、3:2、4:3 是居中的 LCD 参考区域，不是相机识别的画面。仅收到有效 `pilot_grid_view_v1` 后提供自动取景；丢失后等待，不猜边界。保留 G1 和原有自定义样式。 | Grid DSO → Canvas → 模拟 LCD：三档黄金分割各 8 个矩形，16:9 内叠加 2.39:1 主画幅和 50% 遮幅共 18 个，关闭清空。真机取景对齐、休眠和菜单切换待验；失去画布后按显示状态重试。 |
| `sigma_ui` 0.1.0-test.7，A6700/A7C2；`sdk/pilot_sigma_*` | FX30 页面宿主，动态模块与选项只读快照、选项注册状态和下次启用分列、隐藏 SDB 内容、外部页及回放插件、滚动/返回/触摸、Grid 让位。`test_sigma_pages`、`test_canvas_input`。 | 没有经过验证的输入、字体、帧缓冲和照片 UID 提供方，不挂 Fn、不抢快门、不自动打开。当前不是完整快捷菜单；模块开关和选择弹层仍走原 MenuUI。未提供实际加载计时、错误详情或机内测速。 |
| `lcdcal` 0.2.0-test.1，A6700 | [FX30 LCD 校色预览模块](../modules/lcdcal/README.md)：七项首页、八项 ±7、24 色/灰阶/RGB/纯色测试、三组 JSON 和临时试调。本地 DSO、Canvas、菜单与 AArch64 构建通过。 | 0.3.0 已写 SD；0.5.0 仅本地：取景、回看共享源表只读试算，增加全屏色卡及图层绘制状态。两版 AArch64 菜单与双镜像 CP 分段回放通过，未部署。已只读核对原厂矩阵、3×49 曲线、亮度往返及 HDMI 对照。实机核对取景及三种单张回看页面的静态登记，取样后在主机模拟红 +6、比较与恢复；AP 模型已实机区分照片取景、P4 视频待机取景与 P1 单张回看，已排除 P2 缩略图索引和 P3 原厂菜单，未确认前台对象或写面板，真机整屏校色、休眠与 HDMI/成片隔离未验。 |
| `pplut_still`、`utils` | `nonvideo_sessions.Lut` 模拟 1–4 号 LUT 照片/显示独立选择、模式失效和 Looks 冲突；`nonvideo_photo.Filters` 离线分槽校验。 | 未确认 FX30 LUT 分配、CL 数据布局与实际成片。原有四套 Looks 未改变。 |
| `comp_photo` 仅 README 和素材 | 自研离线 JPEG 合成；`Shutter` 模拟半按/全按、主图序号、过热、空间、连拍和预拍互斥。用上游 `cap=76 kept=0 drop=76` 作为失败用例。 | 未复现机内采集；无实时 ND、Live Comp 写回、真实快门事件、RAW 解码或机内 HDR。 |
| `handheld_assist`、`auto_recog` 仅元数据与素材 | 本地 `Assist` 阻尼、失效、换镜模型；`Recognition` 只在给定可用集合内按间隔轮换、锁定暂停、退出还原。 | 没有稳定器数据源、真实识别或 AF 写入，模拟阈值不是相机规格。 |
| `pilot_share` 0.3.8、`ai_wb` | `Share` 限单张、接收端、一次确认，取消/断网/换片失效，编辑、FTP/SDB 冲突拒绝。`wb_result` 缺失、超时或越界保留 AWB。 | 没有设备发现、网络发送或 AI 推理；`ai_wb_backend.h` 只有后端契约。 |
| `sigma_live_sd_bench.c` | 仅注入模拟文件系统；槽位二次确认、容量、独占创建、分块中断与本次句柄清理。 | 不是真实测速，未修改 `cardspeed`。 |

## ABI、许可与核心差异

本地 LP64 编译探针（`PILOT_MODEL_FX30`，`sizeof`，字节），三套 `PILOT_ABI_VERSION=2`，`PilotApi.cp_mem` 偏移 72，`PilotUiOption.on_change` 偏移 40，旧注册接口是 `pilot_ui_register_options_v1(name,options,count)`。不要根据 ABI 数字互换函数表。

| `patch/pilot.h` 版本 / SHA-256 前缀 | Api / File | Log / ModuleLog | CpMem | UiOption / UiPage |
|---|---:|---:|---:|---:|
| 设备冻结 `/root/pilot-check-1226` · `258becafdaf3ebca` | 88 / 64 | 8 / 16 | 48 | 56 / 72 |
| 安装锁 `827b900` · `2b92590c0ae12b96` | 88 / 64 | 8 / 16 | 56 | 56 / 72 |
| 参考 `cb931dc` · `7e2d6e99a63e4d0c` | 88 / 64 | 24 / 40 | 56 | 56 / 72 |

- Canvas 签名与动态解析表在 `pilot_canvas/shared.h`。`attach_v2(void*,int)` 只由已验证 LCD 宿主调用；`run_on_ui_v1(fn,user)` 排队等待 250 ms，已执行则等待完成；`shared_canvas_v1()` 与 `shared_canvas_ext_v1()` 返回基础与脏区函数表。支持显式提交、批绘制、图表、ASCII OSD 与四个标签；像素经 RGBA4444 量化。未导出任意 widget 绑定、S2 拦截或原厂文字压制，不用空成功伪装。
- `cb931dc:patch/pilot_modules.c` 有加载熔断；`pilot_fsys.c` 有 1 MiB 日志裁剪，Log V2 有额外回调。时序、模块加载隔离、坏配置与崩溃循环恢复必须另审 DSO。上游 `run_pilot_runtime_smoke.sh` 明确仅 A6700，未作为 FX30 证据。`patch/targets/pilot_target.h` 的 FX30 分支未给安全模式按键和挂载 hook；不启用内部缓存、热插拔/卡槽唤醒、Hardware/NPU SDK 或 A6700 地址。未改原厂已有功能。
- 鸣谢 Himpq、Pilot contributors 以及 [NOTICE](../modules/nonvideo/NOTICE.md) 的研究者。SDK、LCDCal 保留 [GPL-3.0-only](../modules/nonvideo/LICENSE) 声明；Canvas 头及字体保留 [MIT](../modules/pilot_canvas/LICENSE)。照片、手持和识别模型不是上游未公开源码。

## 验证、构建和恢复

以下六组摘要为布局模块之前的历史构建。新增 [Menu Layout 与原厂功能边界](../modules/menu_layout/README.md) 单独验证，默认构建仍为 10 个模块。

`pilot/modules/tests/run.sh` 用安装锁跑完整 host 回归；设备用冻结 SDK，基线菜单 `da953d82…` 及专用 V3 和双语测试通过。冻结 SDK 原版导航 fixture 既有 243 行失败，未删除断言或以其他用例冒充。ASan/UBSan：`canvas_fx30 canvas_input menu_opd monitor_canvas grid grid_module sigma_pages lcdcal` 八项通过。系统 Python 本地工具 8 项、仓库 `tools` 回归 59 项通过。无真实卡测速或传输。

WSL ext4 独立输出，先设置冻结 `PILOT_SDK` 和 FX30 `PILOT_A6700_SYSROOT`。从主仓隔离副本构建：

```sh
PILOT_SD_OUT=$(mktemp -d) PILOT_MONITOR_LAB=1 PILOT_GRID_LAB=1 PILOT_SIGMA_UI_LAB=1 bash pilot/modules/build-sync.sh
```

| 选项（`PILOT_*_LAB=1`） | 模块数 | 整包 `SHA256SUMS` 的 SHA-256 前缀 |
|---|---:|---|
| 无 | 10 | `993052aac2981df7` |
| CANVAS | 11 | `05276e6291e29cbe` |
| MONITOR | 12 | `72af659f1ac9dadb` |
| GRID | 12 | `40e32027bf91b112` |
| SIGMA_UI | 12 | `4107688655aed4ed` |
| MONITOR + GRID + SIGMA_UI | 14 | `34a96ba323dbdcc9` |

后三个消费者自动带 Canvas。组合相对次序 MenuUI → Canvas → Monitor → Grid → SigmaUI；限 15 个模块，超额和旧 SO 混入测试均拒绝。各包 AArch64、GLIBC ≤2.17、无 TEXTREL、FX30 标记、清单和哈希通过。默认与本地 1A 基线相比，模块清单和 9 个非菜单 SO 逐字节一致。`pilot/local/nonvideo-20261229/` 是忽略入库的预览和核对件，**不是卡包**，无个人配置。旧 1A 候选未覆盖。

下次先只读取证：LCD 图像区域与重绑、快门/对话框优先、真实后屏读回和 HDMI 隔离。未确认之前不开放写入。进入真机验收仍需旧卡备份、单模块对照、30 分钟与 100 次切换、休眠、WBI 和拔电冷启。失败先停止功能，确认无写入后关机，整组恢复原菜单、模块、清单、配置并保护个人文件；读回异常停止自动操作。不引入后台重放。
