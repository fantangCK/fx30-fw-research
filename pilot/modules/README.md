# Pilot 模块目录 · FX30 6.01

这里是源码，不是 SD 卡目录。设备包使用 `build-sync.sh`，单模块仍使用 `<模块>/build.sh [输出路径]`。在 WSL ext4 上编译；完整包需要冻结的 `PILOT_SDK`、`PILOT_A6700_SYSROOT` 和独立的 `PILOT_SD_OUT`。完整包不包含个人 SDB 配置，不要整目录覆盖在用卡。

| 目录 | 职责 |
|---|---|
| `common/` | 共享 ABI、appFw 定位、CP/UIPC 头文件及六个单源模块的构建逻辑 |
| `videomodel/`、`playback/` | 视频模式、录制参数、回放保护；生成表和生成器分开保留 |
| `raw/`、`burst/`、`looks/` | RAW / ADC14、连拍、创意外观 |
| `checks/`、`fan/`、`fwverify/`、`cardspeed/` | 状态检查、风扇、固件检查、卡速 |
| `sdb-fx30/` | 独立调试模块，不在标准包中 |
| [experimental/](experimental/README.md) | `features.c` 为离线计算，`contracts.h` 为未实现的结构声明；闪光灯只留参考 |
| `tests/` | `bash tests/run.sh [原厂appFw.so]`；导航测试须匹配对应上游 SDK |
| `qemu/`、`qemu-frames/` | 模拟器工具与历史本地缓存，非发布模块 |

设备菜单由 `../tools/build-device-menu.sh` 使用冻结 SDK 构建。不要把模拟器 SO 当作真机菜单。模块 ABI、独立加载顺序和回滚边界不因共用构建脚本而改变。

### videomodel 迁移

原 `opengate/` 改为 `videomodel/`，真机模块、SONAME、菜单注册均为 `pilot_videomodel.so`。同步更新 `modules.json`、`modules.meta.json`、`modules/pilot_videomodel/config.json`、菜单与诊断模块及校验清单，不得双加载。保留旧模式查询符号及 QEMU 专用 8.3 短文件名。换卡包之前先用旧模块显式恢复 Standard 并核对 stock；备份原卡，保留自定义 SDB、RAW 和 Looks。异常时整组恢复原模块、菜单、配置和清单。
