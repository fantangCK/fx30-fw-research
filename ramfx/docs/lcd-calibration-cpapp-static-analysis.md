# FX30 6.01：cpapp-b 面板校色设施静态分析（阶段 2/3 证据报告）

接续 `lcd-calibration-feasibility.md`（阶段 1，appFw 侧）。本文固化 cpapp-b.bin
阶段的交叉引用分析结果。工具：`ramfx/tools/lcd-vph-analyze.py`（可重跑）。

**所有地址已修正为真实基址：`VA = file_offset + 0x108000`**
（依据 `fx30-qemu/docs/analysis/opengate-cp-image-contract.md` §3 段描述表实证：
四段 delta 均为 0x108000，boot 跳转目标 0x108010 与 file+0x10 自洽）。
阶段 1 之前按 base=0 的扫描全部作废——这解释了为何当初零 xref。

## 1. 决定性正面证据：完整的面板控制命令族存在于 FX30 CP

file `0xb3be80+`（VA `0xc43e80+`）是 C++ 命令类注册表，条目 stride 0x2c，
布局：`+0x00` 共有基类指针 / `+0x04` 类名字符串 / `+0x10` 链表 next /
`+0x14,+0x18,+0x1c,+0x20,+0x24,+0x28` 六个函数指针（thumb，奇值），
其中 `+0x14`(0x65a34b) 与 `+0x1c`(0x65a30b) 全条目共有（基类方法），
其余四个随条目变化 = 各命令的实现虚函数。

已确认注册的命令类（同一注册表内物理相邻，绝无命名巧合）：

```
VdfDisplayCmdSetMonitorLut              entry VA 0xc43efc
VdfDisplayCmdSetPanelColor              entry VA 0xc44004
VdfDisplayCmdSetPanelColorMode          entry VA 0xc44030
VdfDisplayCmdSetPanelColorTemperature   entry VA 0xc4405c
VdfDisplayCmdSetPanelBrightness         entry VA 0xc43fac
VdfDisplayCmdSetPanelBrightnessSlope    entry VA 0xc43fd8
VdfDisplayCmdSetOsdAlpha / SetOsdLuminance / SetOutputColorimetryPolicy
VdfDisplayCmdSetLineOut / SetLineValidBitWidth
```

**`SetMonitorLut`、`SetPanelColor`、`SetPanelColorTemperature` 在 FX30 CP 固件里
是一等公民命令**，与 ZVE10 的 VPH 校准设施同族。MonitorLut 处理器内出现
命令字 `0x2001` 与字段 `0x11b`（=283，与 appFw 侧 Panel Color 消息字段
0x11b 吻合——AP/CP 消息契约对上号了）。

已实现虚函数入口（file offset，VA = +0x108000；取址时奇值 &~1）：

| 命令 | 四个 per-entry 函数（file） |
|---|---|
| SetMonitorLut | 0x553806 / 0x553776 / 0x553786 / 0xd7768 |
| SetPanelColor | 0x553f66 / 0x553e92 / 0x553ea2 / 0x553ed0 |
| SetPanelColorTemperature | 0x55529e / 0x5540ea / 0x5540fa /（第4个被输出截断，重跑可查） |
| SetPanelColorMode（附） | 0x5540e6 / 0x553f6a / 0x553f7a / 0x553fca |

（上表由注册表原始值 0x65b807 等 &~1 后减 0x108000 换算，供下一轮反汇编直接使用；
精确的权威取数方式是重跑 lcd-vph-analyze.py 的表转储段，勿手抄本文。）

## 2. 数据格式证据：矩阵格式升级、LUT 证据存疑

**3×3 矩阵**：file `0xccba6b+` 存在密集矩阵簇，但**不是 ZVE10 的 u16 格式**。
字节模式实证为 **u32 3×3、对角 0x00000200（Q2.9 装入 32 位）、36 字节记录**。
即 XR 代面板矩阵位宽翻倍（16→32bit），ZVE10 的 18 字节 payload 布局不可照抄，
算法层输出时需按 u32 重打包。

**33 点 1D LUT**：全镜像扫出 **182 处**「33×uint16 单调非降、首值≤32、
末值 1024..2047」签名（分布 file 0xb4xxxx..0xb7xxxx 数据段，VA 0xc5xxxx..）。
但**三通道相邻性测试为零命中**——没有任何一处满足 3 条 LUT 在 160B 内相邻。
两种解释：(a) 这些是面板 gamma/亮度曲线而非 RGB 校准 LUT（面板驱动本来就有
gamma 表，182 个散点更像这类）；(b) 校准时模板不在镜像静态区、运行时从
Flash 校准分区载入或按通道分开放置。**ZVE10 式 16 对源模板的静态证据目前不成立**，
阶段 1 的"未发现 33 点 LUT"结论修正为"有 33 点表但不像校准模板"。

矩阵簇之后（file 0xccbc40+）紧跟含函数指针对象的记录表（0x5d622f/
0x5d662d/0x5d6537 等聚集代码 VA + 小参数 0x124/0x19a），疑似面板参数
注册记录——下一轮值得解剖。

## 3. 处理器架构事实（决定"纯内存"可行性边界）

SetMonitorLut 处理器实证只做**消息序列化**：写命令字、组包、`blx` 发送——
真正碰硬件的消费者在消息队列下游的显示任务里（深层，尚未追踪）。
整条链跑在 **CP** 上（QEMU 红线：CP 不可执行，无 QEMU 验证路径）。
纯内存写必须从 AP 侧跨 PCIe/共享内存打到 CP 内存——OG 线的 CP 表写入
已证明该通道存在，基础设施不缺。

## 4. 三问裁决（当前置信度）

| 问题 | 裁决 | 依据 |
|---|---|---|
| **Q1 槽位可达性** | **未决，偏正面** | 命令族确证存在；工作槽位置未定位（须追下游消费者）。若在 CP 私有 RAM，需确认 AP→CP 共享窗覆盖；OG 已有 CP 写通道先例 |
| **Q2 重推机制** | **未决，弱正面** | 命令走消息队列 → 显示管线是"活"的异步架构（与 ZVE10 同类），理论上存在运行时再下发路径；但 dirty flag/亮度重推的具体证据未拿到 |
| **Q3 数据格式** | **部分确认** | 矩阵=u32 Q2.9×9（36B）；33 点 11bit 表大量存在但校准模板布局未证实；命令契约字段 0x2001/0x11b 与 AP 侧吻合 |

## 5. 结论与下一步

**裁决：条件性 GO——设施存在是确证，纯内存可行性仍挂在两个未决项上。**
与阶段 1 相比，"FX30 有没有这套东西"已经从猜测变成实证；剩下的问题
从"有没有"收窄为"槽在哪、谁刷它"。这两个问题都有具体的继续攻击点：

1. **追下游消费者**（纯静态，离线）：从四个 SetMonitorLut 虚函数
   （0x553806 等）跟进 `blx` 发送目标，找消息队列的接收端显示任务；
   在接收侧找 DRAM 槽位拷贝与触发标志。工作量估计 1-2 轮集中分析。
2. **解剖 0xccbc40+ 面板参数记录表**：若它是 panel_type → 参数集 的
   注册表，直接给出模板/槽位布局。
3. **appFw 侧补查**（AArch64）：MSG_ID_INFRABB_VIDEO_DISP_SET_PANEL_COLOR
   的消费者是 UIPC 直发 CP 还是本地处理——决定 AP 注入点的位置。
4. 真机验证设计（写入-看屏-断电还原）成本极低，但**必须等 1/2 给出
   槽位地址后才能动手**。

**不建议现在做的事**：不要因"182 个 LUT 签名"直接尝试内存注入——
未证实布局前写错位置轻则无效重则花屏惊吓；不要照搬 ZVE10 的
0x50 通道步距/18 字节矩阵/16 对模板布局，XR 已全部改宽。
