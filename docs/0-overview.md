# 0 — FX30 固件逆向项目总览

## 按任务查找

| 任务 | 从这里开始 |
|---|---|
| 了解使用方式 | [RAMFX 临时菜单](../ramfx/README.md) · [Pilot 框架与模块](../pilot/README.md) · [Windows 工具](../tools/README.md)。两条线独立构建和加载。 |
| 判断功能是否可用 | [实测索引](13-tested-content-index.md) · [OG / HD OS 支持矩阵](../ramfx/docs/og-os-support-matrix.md) · [版本验收](14-version-validation.md) |
| 开发与回归 | [RAMFX 维护规范](12-ramfx-maintenance.md) · [QEMU 对照](5-qemu.md) · [研究日记与会话索引](1-research-diary.md) |
| 查看待办 | [RAMFX 纯内存移植计划](16-ramfx-puremem-port-plan.md)：温度、照片散热、取景叠加和 OPD；计划不代表正式支持。 |

## 专题与验收文档

下列文档按研究顺序排列。保留原文件编号和路径，便于追溯历史引用。

1. [研究日记与 Codex 会话索引](1-research-diary.md)
2. [Open Gate](2-open-gate.md)
3. [PDT 注入与快照恢复](3-pdt.md)
4. [静态 RAW 的 14 位读出调查](4-raw-adc.md)
5. [QEMU 部署与操作](5-qemu.md)
6. [RAW 菜单补丁](6-raw-menu-patch.md)
7. [ADC14 模式请求与 ARW 标签取证](7-adc14-mode-trace.md)
8. [CP RAW14 静态分析](9-fx30-cp-raw14-static.md)
9. [ARW14 样片分析](10-arw14-analysis-2026-12-23.md)
10. [外接闪光灯交互链](11-flash.md)
11. [RAMFX 维护与构建入口](12-ramfx-maintenance.md)
12. [已验证内容索引](13-tested-content-index.md)
13. [版本交接与快速验收](14-version-validation.md)
14. [Pilot 与 RAMFX 安装完整性](15-install-integrity.md)

## 当前结论

- **ADC14 运行时模式：正式成功加入。** 2026-12-23 的 V9.4 真机记录已确认 Force selector A000 生效，回读 `ID 0000A000 / Index 25`，A000 下条纹显著减少；原理、证据链和边界统一写在 [7-adc14-mode-trace.md](7-adc14-mode-trace.md)，其他文档不重复展开。
- **ADC14 ≠ 已证明最终 14-bit ARW。** 仍需完成 A100/A000 同场景成对 ARW、黑场、有效位统计和连续拍摄不回跳验证；不要把 A000 模式成功重复表述为 ADC 位深最终验收。
- ~~RAW 菜单 v2 三槽补丁~~ 已退役：单独固化 RAW 菜单/格式路径不含 ADC14 联动，RAW 文件类型与 14-bit 读出统一由 RAMFX/Pilot 承担（见 `ramfx/`、`pilot/`）。QEMU 侧补丁器仍留在 `qemu/kit/overlay/tools/` 供模拟研究。
- 无损压缩 RAW 已有真机出片记录；无压缩 RAW 仍是实验项。
- QEMU 长运行 slab 崩溃根因已定位并通过 initrd/DDR 布局修复。
- 空闲黑屏由原厂节能计时触发，不是 RAMFB/GPE 故障。

## 证据等级

- **正式成功**：有真机或可复现的完整验证记录。
- **有条件成立**：路径已确认，但最终产物或边界仍待验收。
- **实验中**：只记录路线和失败原因。

固件修改后上机前必须按相应流程清理 WBI。仅导入 RAMFX 临时菜单不属于固件刷写，不为此单独清理 WBI。QEMU 结果不能代替真实拍摄验收。

