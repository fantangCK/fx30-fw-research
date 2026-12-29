# Pilot 模块目录 · FX30 6.01

这里是源码，不是 SD 卡目录。设备包使用 `build-sync.sh`，单模块仍使用 `<模块>/build.sh [输出路径]`。在 WSL ext4 上编译；完整包需要冻结的 `PILOT_SDK`、`PILOT_A6700_SYSROOT` 和独立的 `PILOT_SD_OUT`。完整包不包含个人 SDB 配置，不要整目录覆盖在用卡。

| 目录 | 职责 |
|---|---|
| `common/` | 共享 ABI、appFw 定位、CP/UIPC 头文件及六个单源模块的构建逻辑 |
| `videomodel/`、`playback/` | 视频模式、录制参数、回放保护；生成表和生成器分开保留 |
| `raw/`、`burst/`、`looks/` | RAW / ADC14、连拍、创意外观 |
| `checks/`、`fan/`、`fwverify/`、`cardspeed/` | 状态检查、风扇、固件检查、卡速 |
| `sdb-fx30/` | 独立调试模块，不在标准包中 |
| `monitor/` | OPD 测光示波器；仍需 FX30 测光源与显示接口，不依赖 LCD 像素探针 |
| `precapture/` | 可选异步预拍引擎；待机身提供快门及编码照片 |
| `usb_storage/`、`usbssd/` | 可选 USB 只读检测及 SSD 外录阻断原因；不提供录制目标 |
| [experimental/](experimental/README.md) | 电脑端视频流监看、预拍和外录工具，闪光灯仅 EXIF 核对；不随设备打包 |
| `tests/` | `bash tests/run.sh [原厂appFw.so]`；导航测试须匹配对应上游 SDK |
| `qemu/`、`qemu-frames/` | 模拟器工具与历史本地缓存，非发布模块 |

设备菜单由 `../tools/build-device-menu.sh` 使用冻结 SDK 构建。不要把模拟器 SO 当作真机菜单。模块 ABI、独立加载顺序和回滚边界不因共用构建脚本而改变。

### videomodel 迁移

原 `opengate/` 改为 `videomodel/`，真机模块、SONAME、菜单注册均为 `pilot_videomodel.so`。同步更新 `modules.json`、`modules.meta.json`、`modules/pilot_videomodel/config.json`、菜单与诊断模块及校验清单，不得双加载。保留旧模式查询符号及 QEMU 专用 8.3 短文件名。换卡包之前先用旧模块显式恢复 Standard 并核对 stock；备份原卡，保留自定义 SDB、RAW 和 Looks。异常时整组恢复原模块、菜单、配置和清单。

## FX30 6.01 机内实时取景温度（待真机验收）

`系统诊断 → 实时取景温度` 是独立于电脑工具的机内开关。需配套构建的 `pilot_menu_ui.so` 和 `pilot_checks.so`，菜单先加载；旧菜单无接口时显示不可用。默认关，按一次启用，再按关闭。ON 表示采样已启用，不保证读数有效。只读 UPM 镜像，AD 与温度需吻合，计数变化后才显示 `UPM 38.5 C` 等文字；不将其标成已校准的 CMOS 温度。正常约 2 秒采样，异常退避至 8 秒，缓存 3.5 秒过期。原厂同一文字控件可见、Pilot 提示或 Canvas 占用时让位。不写 CP、风扇、PDT 或录制缓冲。

WSL ext4 冻结 SDK：菜单基线 `da953d82…`，`test_lv_temp`、`test_checks`、菜单中英和导航测试通过，AArch64 / GLIBC 2.17。测试件 `pilot/local/lv-temp-20261228-192152/` 只含配套 SO 与 SHA256SUMS，不是整卡包。未上机。验收前先恢复 Standard，备份原卡；验证开关、提示让位、原厂取景/录制、停止清屏、休眠唤醒、WBI 与拔电冷启。设置仅在进程内，长时间停顿后重新取样，不做持久重放。异常时关开关，关机后还原配套旧菜单、诊断模块及对应清单。
