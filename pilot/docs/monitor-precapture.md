# FX30 6.01｜监看与预拍摄验收记录

## 03 监看工具

### 上游 Canvas 路线：示波不要求 LCD RGB 帧

本地 `pilot/upstream` 827b900。`modules/pilot_canvas/canvas_target.c` 只注册 A6700 2.00、A7C II 2.01；菜单支持 FX30 不代表 Canvas 支持。`pilot_canvas.c` 工作线程约 10 Hz 请求 `canvas_cp_read_opd`，`canvas_cp_sensors.c` 从测光网格解码 RGGB，选择 WB/色彩矩阵与 Rec.709 或 S-Log3。`canvas_scope_widget.c` 的 Luma/Parade/RGB Wave 是每列最高四格均值曲线，RGB Hist 是各 32 桶；不是逐像素视频波形。`canvas_scope_raster.c` 生成独立 RGBA4444 纹理，菜单 `pilot_lv_text_widget.inc` 提供 Canvas 宿主挂接。原厂直方图控件参数不是这条链的输入。

`modules/monitor/opd_scope.h` 为独立离线处理，`opd_curve.h` 保留上游 MIT 声明。输入严格限定为完整小端 12-bit 样本（44×32 或 48×26，每格 8 字节、分两行），WB 关闭。不猜机型、地址、活动行或尾部；不合规整组拒绝。`modules/tests/test_opd_scope.c` 主机、ASan/UBSan 和 AArch64 编译通过。本地 `local/capture-lab-WqFifN/compare_opd.c` 提取上游对应函数，对 128 组模拟网格的 RGBY 列曲线和 RGB 计数逐项比对一致，不含显示平滑、白平衡或真机校准。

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

仅需 `PILOT_MONITOR_LAB=1`。Monitor 0.2.0 不再导出 RGB 接口，不加载 lvframe，不注册 LCD/EVF 帧通知，不再轮询原厂直方图。菜单可独立初始化，来源缺失时选项退回默认值。旧版像素级伪色、参考线和 LCD 校色已移除，不由测光网格模拟。需验证 FX30 实际测光源、曝光响应和 LCD 叠加生命周期。旧链路见[历史取证](lvframe-forensics.md)。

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
- WSL ext4 六件 `menu_ui/lvframe/monitor/precapture/usb_storage/usbssd`，AArch64、GLIBC 2.17、无 TEXTREL。`pilot/local/capture-lab-WqFifN/` 为私有增量测试件，不含 Host 控制、整卡清单或个人配置。未验证真机显示、机身按键、实际照片或写卡、热插拔、休眠/WBI/拔电冷启。无自动重放。
- 本轮未上卡，无需设备回退。后续受控试机前先确认 Standard，完整备份卡一模块、配置和清单。异常时停测、关机离线恢复同一套备份，保留原 SDB 配置；不热替换 SO。

## 历史验收与回退（不同版本）

- WSL Ubuntu ext4 交叉编译；`modules/build-sync.sh` 独立开关 PILOT_MONITOR_LAB、PILOT_PRECAPTURE_LAB 默认 0；验证双关/双开，三份新 SO 二次构建逐字节相同。通用构建清单不等于机主定制清单。
- 菜单 Host、`modules/tests/run.sh`、视频实验回归和原厂描述表比对通过。新增用例覆盖输出边界、色阶、参考线、LUT、取消、超时、环形淘汰、写失败和同名保护。Python 9 项通过。未验证机身、性能、真实 SD 卡写入或录制。
- `local/monitor-release` 定制覆盖包：两包均保留 SDB、原 ADC14 write-sync 和卡速限制解除模块，不含 Wi-Fi 密钥，不启动 fwverify 或闪光灯。default.zip 使用关闭 OG 实验的 videomodel，不加载两新模块；experiment.zip 沿用此前 OG 实验版并加载两新模块，选项默认关闭。两包均检查 AArch64、GLIBC ≤2.17、FX30 标记、入口、ZIP CRC、包内 SHA-256。
- 未覆盖 G。部署前完整备份卡一；先显式回标准模式，关闭自动恢复，关机离线操作。恢复时用原备份还原清单、SO 和偏好，或用 default.zip 回到非 OG 实验构建。保留原 wifi.conf，重新冷启动。默认包不是原厂固件。
