# FX30 6.01：RAMFX 机背 LCD 校色可行性（只读静态分析）

## 目标与边界

仅调整机背 LCD。不以 Creative Look、拍摄白平衡、录制 LUT 或 HDMI 变色代替。无需新常驻进程；第一版不保存配置、不后台轮询。本文未在真机发送显示命令。

## 参考实现

`reference/ZVE10-Plugin/include/zvp_color_cal.h` 和 `src/zvp_color_cal.c`：每通道 33 点、11 位、通道跨度 0x50，另有 3×3 MatrixA。`write` 路径约 1004–1032 行，源模板同步见 1085 行以后。工作槽、源模板、更新通知是三件事。色温/色调/饱和度/对比度/Gamma/RGB 增益是算法层，非八个固件开关。亮度档、原厂基线和实测预设依赖面板，不能挪用地址和 D65 参数。

## FX30 静态证据

下列为 `menu-root/usr/lib/appFw.so` 的相对虚拟地址，非 CP 地址。用 `aarch64-linux-gnu-objdump -d --start-address=... --stop-address=... appFw.so` 复查。

| 路径 | 证据 | 结论 |
|---|---|---|
| Panel Color | `0x2b66e04` 装入 8，`0x2b66e14` 调 `0x2dd0524`，`0x2dd054c` 调 `0x2debb54`。包装器只接受 1..16，消息字段 0x11b，负载 03、值。 | 仅证明存在 16 个合法输入和一次固定值 8 调用，不证明 8 是中性、调节轴是什么或只影响 LCD。返回 0 不代表可见效果已生效。 |
| Panel Color Temp | `0x2d837cc` 日志引用 `0x394fb80`：`model::sequence_set_evf_color_temp::run()`；经 `0x2dd0024` 到 `0x2deac94`，0..4 映射到 4..8，5 直接成功返回。 | 已见调用者针对 EVF，不能据名称认定为 LCD 色温。 |
| CP | `cpapp-b-stock.bin` 有 PanelColor、PanelColorMode、MonitorLut 独立命令名和 LcdColorMode/VfColorMode 日志。 | 命令名称不足以确定输出路由。未发现与参考一致的静态小端 33 点线性 11 位 LUT；不排除运行时生成、压缩或不同排列。 |

## 继续验证顺序

1. 追踪 CP 的 `SET_PANEL_COLOR` 分发、实际消费者及输出选择；确认是否有可读取的当前值。不要把 8 当作回滚值。
2. 仅在能获取初始值和确认显示路由后，临时小步 A/B、恢复并回读。测试 Still、Movie、回放和亮度切换；固定曝光和白平衡，用外部测量观察 LCD，同时检查 HDMI 采集、录制色块和 RAW，不能只凭机背观感判断隔离。
3. 若仅为单轴档位，菜单只命名为面板色彩调整。完整校色须另证 LCD 专用矩阵、LUT 格式、活动槽及刷新机制。未证实时保持功能关闭。D65 需要目标面板实测。
