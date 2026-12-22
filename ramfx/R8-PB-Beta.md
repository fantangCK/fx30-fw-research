# R8 PB Beta · FX30 6.01

本候选版只处理回放配置，未解决或验证真机持续解码。默认 R8 包不变。候选版使用独立目录 `ramfx/prebuilt/fx30-6.01-r8-pb-beta`。切勿热叠加不同包。退出时关闭 Playback，再回 Standard。若操作异常，停止测试，正常关机后冷启动，核对原厂设置。清理临时文件与撤销已生效设置是两件事。

## 样片证据

[逐片记录](og-clips-audit.json) 由 `python ramfx/tools/audit-og-clips.py dumps/og` 生成。FFmpeg 严格解码六段共 744 帧。DTS 连续，排序后 PTS 连续。C0577、C0578 的 H.264 Level 6.0 与 XML 中的 L52 不一致。C0580 为 Level 6.1，XML 写 L51、3840×2560，实际帧为 5760×3840。没有证据表明修改 XML 能修复解码，原片及 XML 均未改动。

## 机内路径

- 4K OG 25p 与 50p 使用相同尺寸。保持原来 25p 录制配置进行对照，不开放 50p 录制开关。以 4K OG 和 Playback On 分别检查 C0576、C0577、C0578，记录播放到末尾、退出、再次打开的结果。
- 5.7K 样片 C0580 需使用 5.7K OG 自身的 libmpr 校验表。候选版允许在已准备的 5.7K OG 下开启 Playback。两种配置不能混用。此变更仅解除前置校验冲突，没有分配新的硬件解码缓冲。5.7K 仍有定格风险。
- 6.01 离线执行表明，0x2286a8 的输入 +0x10 与生成的 +0x54 是不同字段。0x2174ac 读取前者。将 +0x54 的 10–13 直接作为 +0x10 不足以证明 50p 通道。相同生成值 11 可走不同表行。下一步需真机故障时的 +0x10、+0x54、解码器返回码及首个错误日志。现有 playback-601-im.log.txt 只记录了早期映射保护拒绝。

## 校验

`python ramfx/tools/playback601.py` 覆盖匹配与错误配置、格式分类和通道选择。菜单测试覆盖已准备和已切换模式。文件夹具通过 124 次几何与 10 次解码器失败回滚。离线传输模拟通过。无真机或 QEMU 播放验收。

| 文件 | SHA-256 |
|---|---|
| ramfx-menu.so | ef1edad9c3942167c327b27e8a5f6adb2ce31a3c74a6530ec8322920c9386055 |
| ramfx-trigger.so | 8f4129c8f32ae53a4cccefe84cedb977fcdf858659b6f3fad8313dc01e8fdedf |
| RAMFX-R8-PB-Beta-601.zip | ac03a853d5928db5b6803003ff47283622806cc044804822e25b75b2b17783fa |
