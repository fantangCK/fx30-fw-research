# Pilot 模块目录 · FX30 6.01

这里是源码，不是 SD 卡目录。设备包使用 `build-sync.sh`，单模块仍使用 `<模块>/build.sh [输出路径]`。在 WSL ext4 上编译；完整包需要冻结的 `PILOT_SDK`、`PILOT_A6700_SYSROOT` 和独立的 `PILOT_SD_OUT`。完整包不包含个人 SDB 配置，不要整目录覆盖在用卡。

| 目录 | 职责 |
|---|---|
| `common/` | 共享 ABI、appFw 定位、CP/UIPC 头文件及单源模块的构建逻辑 |
| `videomodel/`、`playback/` | 视频模式、录制参数、回放保护；生成表和生成器分开保留 |
| `raw/`、`burst/`、`looks/` | RAW / ADC14、连拍、创意外观 |
| `checks/`、`fan/`、`fwverify/`、`cardspeed/` | 状态检查、风扇、固件检查、卡速 |
| `sdb-fx30/` | 独立调试模块，不在标准包中 |
| [`menu_layout/`](menu_layout/README.md) | `PILOT_MENU_LAYOUT_LAB=1`，只读 `layout.json` 调整菜单显示顺序；不调整加载顺序 |
| `pilot_canvas/` | FX30 LCD 双槽画布、Monitor 专属反馈、共享绘图与重绑；按消费者自动加入 |
| `grid/`、`sigma_ui/` | 构图和快捷页实验模块，默认不打包；未接真实图像视口与输入 |
| [`lcdcal/`](lcdcal/README.md)、`nonvideo/` | `PILOT_LCDCAL_EMBED=1` 复用 Canvas 槽，或 `PILOT_LCDCAL_LAB=1` 独立加载。8 位 Canvas 居中/全屏色卡、图层状态、三预设和 CP 源表只读试算；无后屏写入。Himpq / Pilot contributors 的许可和署名见 [非视频核对表](../docs/nonvideo-matrix.md) |
| `monitor/` | 44×30 OPD 测光和示波面板，只提交给配套 Canvas，非 LCD 像素源 |
| [`rawvideo/`](rawvideo/README.md) | `PILOT_RAWVIDEO_LAB=1` 独立 12-bit Bayer → DNG 序列写入端；只读视频模式，未接入机身 RAW 源和 REC |
| `precapture/` | 照片预拍（RAW/JPEG）；视频预录列入后续计划，不随当前模块发布 |
| [`usbssd/`](usbssd/README.md) | USB 诊断、照片副本、外录开关/槽位/弹出；独立 Host 与原厂卡槽代理尚未接入机身，外录保持关闭 |
| [experimental/](experimental/README.md) | 电脑端视频流监看、预拍和外录工具，闪光灯仅 EXIF 核对；不随设备打包 |
| `tests/` | `bash tests/run.sh [原厂appFw.so]`；导航测试须匹配对应上游 SDK |
| `qemu/`、`qemu-frames/` | 模拟器工具与历史本地缓存，非发布模块 |

设备菜单由 `../tools/build-device-menu.sh` 使用冻结 SDK 构建。不要把模拟器 SO 当作真机菜单。模块 ABI、独立加载顺序和回滚边界不因共用构建脚本而改变。

### videomodel 迁移

原 `opengate/` 改为 `videomodel/`，真机模块、SONAME、菜单注册均为 `pilot_videomodel.so`。同步更新 `modules.json`、`modules.meta.json`、`modules/pilot_videomodel/config.json`、菜单与诊断模块及校验清单，不得双加载。保留旧模式查询符号及 QEMU 专用 8.3 短文件名。换卡包之前先用旧模块显式恢复 Standard 并核对 stock；备份原卡，保留自定义 SDB、RAW 和 Looks。异常时整组恢复原模块、菜单、配置和清单。

## FX30 6.01 温度（待真机验收）

- **06 散热管理 → 机身温度**：按确认读取一次。具名机身温区、UPM `CAB_TEMP` 估值及 `BOX raw` 的区别见[菜单说明](../docs/menu-v3.md)。不是 03 的温度开关，不参与原有 CMOS/电池峰值统计。
- **03 监看工具 → 温度显示**：独立开关，默认关，按一次启用，再按关闭。只读 UPM CMOS 通道，AD 与半度字段需吻合。约 2 秒采样，异常退避至 8 秒，缓存 3.5 秒过期。原厂文字可见、Pilot 提示或 Canvas 占用时让位。不写 CP、风扇、PDT 或录制缓冲。

历史记录（2026-12-28）：WSL ext4 冻结 SDK：菜单基线 `da953d82…`，`test_lv_temp`、`test_checks`、菜单中英和导航测试通过，AArch64 / GLIBC 2.17。测试件 `pilot/local/lv-temp-20261228-192152/` 只含配套 SO 与 SHA256SUMS，不是整卡包。未上机。验收前先恢复 Standard，备份原卡；验证开关、提示让位、原厂取景/录制、停止清屏、休眠唤醒、WBI 与拔电冷启。设置仅在进程内，长时间停顿后重新取样，不做持久重放。异常时关开关，关机后还原配套旧菜单、诊断模块及对应清单。
