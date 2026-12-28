# qemu/ · FX30 QEMU 模拟器区

在 WSL2 中运行索尼 ILME-FX30 6.01 官方固件的增强套件。上游基础是 [chocotan/fx30-qemu](https://github.com/chocotan/fx30-qemu)（MIT）。

完整部署和故障排除见 [`docs/5-qemu.md`](../docs/5-qemu.md)。

## 统一启动入口

默认用户界面是浏览器，不再依赖 WSLg/GTK 窗口。Windows 运行：

```text
qemu\fx30-start.bat [--port PORT] [--settle SECONDS] [--power-save-off]
qemu\fx30-start.bat -ramfx [--web options]
```

启动器会按项目约定先完整重启 WSL，等待 10 秒，再以无窗口 QEMU 打开 [FX30 网页工作台](http://127.0.0.1:8765/)。发行版名默认 `Ubuntu`，可用 `FX30_WSL_DISTRO` 覆盖。

WSL 中以 root 从仓库根目录运行同等入口：

```bash
bash qemu/start.sh --web --open-browser   # 原厂对照，不加载 RAMFX/Pilot
bash qemu/start.sh -ramfx --web           # RAMFX 原生菜单，浏览器显示
bash qemu/start.sh --web --power-save-off # 长运行实验，bootseq 关闭节能
bash qemu/start.sh -pilot /path/to/prepared-pilot.cpio
bash qemu/start.sh -still --web           # 显式启用上游静态摄影启动桥
```

`--web` 让 `navdriver.py` 使用 `-display none` 并启动本地网页服务；不传时保留 GTK/终端键盘诊断路径。冷启动默认回放一次原厂首次向导并选择 English；追加 `--no-bootseq` 可关闭。`-pilot` 使用已注入 Pilot 的独立镜像，不会临时向基线镜像注入。默认不启用上游 `FX30_NATIVE_STILL` 启动桥，MENU 不再被自动改写成静态影像模式切换；只有 `-still` / `--still-mode` 显式启用该桥。预打包的 Pilot 镜像沿用打包时的模式配置。

`/root/fx30-web.sh` 是 install.sh 部署的基线镜像简易浏览器入口；仓库统一入口优先使用 `qemu/start.sh`。`kit/fx30-start*.sh` 是已安装环境的旧入口，Pilot 启动脚本用于独立实验；日常启动不再使用这些脚本。

网页布局移植自 [ZVE10-Astra-Public](https://github.com/nolan2628/ZVE10-Astra-Public/blob/7e459aa5e8315ba29c4de5bfa5c87ecbbea01986/tools/qemu/astra_web_ui.html)，移植页面以 GPL-3.0 发布，见 [许可文本](kit/ASTRA-COPYING)。参考工程固定在 [`reference/ZVE10-Astra-Public`](../reference/ZVE10-Astra-Public)。浏览器停止请求帧后，后台暂停定时 QMP 抓帧。QMP 抓到的 PPM 帧相同时跳过 PNG 编码，浏览器收到 HTTP 304 时复用已显示的画面。

## 被 git 跟踪的内容

```text
qemu/
  README.md           本文件
  start.sh            WSL 统一启动入口
  fx30-start.bat      Windows 入口，默认浏览器显示
  build-qemu-wsl*.sh  QEMU 编译参考脚本
  kit/                增强套件：overlay、交互工具和安装脚本
    install.sh        安装到 fx30-qemu 克隆
    astra_web_ui.html 网页 LCD、按键和串口日志
    web_console.py    本地网页服务
    fx30-web.sh       基线镜像浏览器模式启动脚本
    navdriver.py      队列式按键导航、bootseq 宏、帧/IMLOG 转储
    keypad.py         终端键盘映射
    fx30-start*.sh    WSL 启动脚本
    ppm2png.py        纯 Python PPM→PNG
    overlay/
      tools/patch-appfw-rawmenu.py   RAW 菜单 v2 补丁器（三槽 15 字节）
      tools/stage-ui.py              打包器，支持 RAW/连拍组合
      tools/run-ui.py                验收器
      runtime/analysis/fx30_qemu.py  速度优化版配置
```

## 被 gitignore 的本地产物

```text
qemu/
  firmware/           用户自备官方固件
  workspace/          运行克隆、构建树、截图、日志
  output/             验收产物
```

固件二进制是索尼版权物，不进入本仓库。
