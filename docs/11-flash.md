# FX30 6.01 外接闪光灯交互链

FX30 固件包含闪光菜单、快门互斥规则、MI 热靴设备分派和 CP 闪光状态处理。机型配置在这些层分别限制闪光。索尼产品支持资料将外接闪光列为不支持。ArcaneLantern 的 FX30 方案已报告规则引擎和 RAM 状态的离线模拟，真机热靴触发与整幅同步仍待验证。[索尼支持](https://www.sony-asia.com/electronics/support/articles/00284790) · [上游验证记录](https://github.com/ArcaneLantern/fx30-open-gate-test#external-flash-with-the-electronic-shutter-new-test-2026-11-27-not-run-on-any-camera)

## 菜单、规则和热靴

| 层 | 固件行为 | 生效时机 |
|---|---|---|
| `appFw.so` 菜单 | LAX 产品列 7 隐藏 Flash Mode、Flash Comp.、曝光补偿联动、红眼和外接闪光设置。上游比对 FX3 产品列 6，共 12 项差异，含页面、菜单项和选项。Wireless Flash 独立 | 菜单再次显示 |
| `appFw.so` 互斥 | 派生键 `0x29F` 结合静态快门类型和像素位移状态。电子快门原路径调目标 `0xC36`，令 Flash Mode 为 Off 并变灰。ZV-E1 对照使用 `0xC37`，在此处使互斥条件失效 | 派生键变化，例如静态 → Movie → 静态 |
| `libObj.so` 热靴 | `InfraHotshoe` 以 BKID `0x01120004` 初始化 42 × 32 B 的运行时表。Sony MI 闪光、旧 Alpha 闪光和无线指令器对应 `0x050505`、`0x010505`、`0x050504`，FX30 三项的原厂映射值都是 `0x04FFFFFF`（不支持） | 附件插入或灯具上电时查表 |

上游 v1 曾试图改 kind-4 action 内的两个 ID。规则引擎实际从规则头取目标函数，action 只决定调用类型，所以 v1 的写法不会改变分派。菜单显示、解除置灰和附件识别可独立失败。[上游规则与热靴表](../reference/fx30-open-gate-test/windows/tools/modding/fx30/build_fx30_flash.py)

## CP 请求和状态

在本地 FX30 6.01 Pilot `cpapp-b.bin`（SHA-256 见 [RAW 调查](4-raw-adc.md)）用 Thumb 反汇编核对下列代码。地址为 CP VA，LiroSeq 基址为 `0x011F6F38`。这些点能跟踪软件请求和状态，尚未与真实附件交换帧按时间关联。

| CP 点位 | 软件行为 |
|---|---|
| `0x30DB50` | `SET_STROBE_MODE`。请求 `+8/+9` 写到 LiroSeq `+0x654/+0x658`，递增 `+0x65C` 的字节计数 |
| `0x30DCF4`、`0x30DD06` | 闪光补偿请求写入 `+0x664/+0x668` |
| `0x30E52E`、`0x30E5E6` | 分别写充电允许 `+0x66C`、热靴闪光状态 `+0x670` |
| `0x30FBEA`、`0x30FCD2`、`0x3109C2` | 分别写控制模式 `+0x684`、外闪状态 `+0x688`、手动功率等级 `+0x6A4` |
| `0x310600 → 0x81040E → 0x80DDBC → 0x7F5AAC` | `SET_STROBE_TEST` 将 `0x015D5F00` 置 1。后续在 `0x7F5A72` 可见读取点。这条独立请求可用于区分测试闪光与曝光同步 |

CP 还保留了 `GetExtInfoFromStrobe`、`SetExtInfoStrobe`、`AUTO_STROBE_STATUS` 和 `ExtSBID/SBEmitState/ExtSBState` 日志线索。仅凭这些名字无法把 `+0x688` 中的值解码为充电完成，也无法确认 TTL 预闪、HSS、无线握手或触发引脚时序。

## 与曝光时序的关系

实际链路需要逐级验证菜单可用、附件识别、灯具/机身状态、实际发光及同一张照片的全幅照亮。测试闪光请求与主曝光触发要分别观察。测试闪光成功只能验证部分路径。

理想逐行曝光模型的全幅共同积分窗口约为 `max(0, T曝光 − T首末行)`。按 4128 行和 [固件标称行周期](4-raw-adc.md) 推算，`0xA000` 首末行约 59.6 ms，`0xA100` 约 25.2 ms。对应 1/15 s 与 1/30 s 分别只剩约 7.1 ms 与 8.1 ms 的理论余量。实际模式选择、发光延迟和脉冲长度均未测，数值只适合设定观测范围。

