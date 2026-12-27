# RAMFX LCD 校色与热区诊断

## 校色边界

RAMFX 先提供离线测量拟合与预览，不向相机写入 `MonitorLut`、`PanelColor` 或 CP 参数。
`ramfx/tools/lcd_calibration.py` 接受固定亮度下的独立 RGB 主色测量：

```text
code,R,G,B
0,0,0,0
...
255,...,...,...
```

要求至少 5 行、严格递增的 8-bit code，并覆盖 0/255。输出是 sRGB transfer 的
256 点逆响应表和可选预览图；它不代表 FX30 的硬件 LUT 格式，也不校正色域/白点。
只有在真机确认活动槽、消息契约、回读和恢复路径后，才可增加写入层。

## 最高温区显示

诊断菜单中的 **Highest Temp** 只在用户确认时读取 `/sys/class/thermal/thermal_zone0..31/`
的 `temp` 文件，显示最高有效值和 zone 编号。`Z7` 仅表示 Linux thermal zone 7，不能称为
传感器温度，也不假定它是图像传感器或最高温区物理测点；缺少节点/格式异常时显示
`Unavailable`。不后台轮询、不改风扇策略、不持久化。

它用于先确认 FX30 运行时是否暴露热区传感器，再决定是否做后续映射。若 QEMU 没有
`/sys/class/thermal`，这是预期的不可用结果，不应以猜测地址替代。
