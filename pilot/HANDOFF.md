# FX30 Pilot 项目移交提示词

给接手者（人或 AI）的完整状态文档。读完本文档再动手；Open Gate 细节另有
`FX30-OG-HANDOFF.md`（证据分级、坐标系、帧率限制），两份都要读。

最后更新：2026-12-11（对应 git `18281c8` 之后的工作树）。

## 0. 硬件/版本基线

- 机身：Sony ILME-FX30，固件 **6.01**（唯一支持版本；6.00 配方缺 payload 不做）
- 上游框架：Pilot（`pilot/upstream` submodule），运行时内存补丁框架
- QEMU 全系统模拟基于 chocotan/fx30-qemu，本仓库做了大量增强

## 1. 红线（违反等于毁机，无例外）

1. **RAM-only 纪律**：本仓库一切相机写入都是运行时内存。不写 flash、不写固件分区、
   不装启动加载器。`reference/fx30-open-gate-test/AGENTS.md` 的 loader 规则适用于
   任何"开机自动运行"的东西——**本项目不做 loader**。
2. **相机 glibc 2.25**：所有模块必须 GLIBC≤2.17（pthread_create/dlopen/dlsym 在
   glibc 2.34 并入 libc 是血泪坑）。验证：
   `objdump -T x.so | grep -o 'GLIBC_2\.[0-9]*' | sort -Vu | tail -1`
3. **appFw.so 是运行时 dlopen 的**，不是 im.elf 的 NEEDED——构造函数同步补丁必失败，
   必须延迟机制（线程轮询/拦截）。
4. **QEMU 不执行 CP**（协处理器）：凡依赖 CP 行为的补丁，QEMU 只能验证加载/不崩/菜单，
   不能验证功能。CP 写入路径（sen_dma）在 QEMU 无意义。
5. **拔电池 10 秒**才是干净复位；电源开关是 suspend/resume，补丁会残留。
6. CRLF 陷阱：Windows 写出的 .sh/.py 必须 `sed -i 's/\r$//'`。
7. 每次 QEMU 实验前完整重启 WSL（`wsl --shutdown`，等 10 秒）。
8. SD 卡镜像簇大小必须 32KB（`mkfs.vfat -F 32 -s 64`），否则相机扫 FAT 卡死。
9. 串口诊断（/proc 操作）会提高 mm/slab 崩溃概率——探索期不要插。

## 2. 模块清单与证据状态

全部在 `pilot/modules/`，结构对齐 upstream。构建产物（`build/`）不入库。

| 模块 | 状态 | 证据 | 备注 |
|---|---|---|---|
| `menu_ui`（upstream 框架件） | ✅ QEMU 验证 | qemu-frames/u42 | 菜单入口/子菜单/返回导航全部通过 |
| `raw` | ✅ QEMU 验证 | 与 v2 RAW 菜单补丁同 15 字节目标 | 三槽运行时补丁（状态互斥组） |
| `burst` | ✅ **QEMU 运行时补丁确认** | qemu-frames/burst-reeval | 菜单出现/可选/禁用框消失有帧证据。真机出片未验 |
| `opengate` | ⚠️ **代码完成，零运行验证** | 仅编译+静态 | 见 §3，最大未知数是 /dev/mem 写 av-cam |
| `oversample` | ⚠️ 初版代码，未链接未部署 | 仅语法检查 | HD 50/59.94p 超采，菜单手动 apply/restore |
| `cardspeed` | 🧊 **冻结** | 编译通过 | 用户决定：只能真机测，不测不写。保留源码参考，**不要构建/部署/测试** |

### QEMU 证据位置
`pilot/modules/qemu-frames/`：burst-reeval（已提交）、u42（menu_ui 证据，未整理提交）等。

## 3. opengate 模块关键事实（最重要也最危险）

`pilot_opengate.c`：Stock ↔ 4K OG ↔ HD 超采 互斥状态机，菜单手动 apply/restore。
六层按 kit 相机验证顺序：CP 表(9) → 存储记录(5×24B) → 输出尺寸 → av-cam(101) →
libmpr(6，2 个 code patch 最后做+icache flush) → LCD(30，可关)。

**未验证风险，按严重度排序**：

1. **`/dev/mem` 写 av-cam 是我新造的路径**（物理 0x401000000+偏移）。真机内核是否放行
   完全未知。失败表现：`avcam rc=-40/-41` 然后整体回滚——设计上无副作用，但没验证过。
2. 存储记录指针链来自静态分析（readcheck.c），运行时解析未验证。
3. **帧率强制 UX 未实现**：菜单标签写了"24/25p only"但无硬拦截。用户选 30p/XAVC HS
   → 花屏或重启。上游 a6700 有完整实现但偏移全部不可移植，需 FX30 专项逆向
   （设置 getter/setter 线价值最高）。
4. 5.7K **被刻意排除在菜单外**（Tier 2：从未上机）。不要加回菜单。
5. N19（MP4 头保持 3840×2160）未实现，kit 里是可选项。

帧率真相（kit 原文校准过）：**机上验证可录只有 23.98p(NTSC)/25p(PAL)**；
29.97p/30p 和 PAL 精确 24p 传感器能读但编码器未适配，**禁止录制**。XAVC HS 4:2:2
录制即重启；4:2:0 有测试者成功过但未表征。

`check_playback.py`（P29 回放修复离线工具）在同目录：可校验/生成 av-cam 补丁副本，
**离线工具，不进菜单不热补丁**，实际有效性未验证。

## 4. CL（Creative Look）子项目状态

目标：破解 CL 矩阵/gamma 表，实现自定义肤质。当前进度：

| 件 | 状态 |
|---|---|
| `ramfx/tools/cl_composite.py` C1 复合引擎 | ✅ PC 验证：24/24 gamma 曲线不变量、U0D Q14 矩阵复合 5/5 性质。数学可信 |
| stock U0D 矩阵静态提取 | ❌ 证伪：registry VA 指向运行时重定位区，静态镜像里没有 |
| 描述符/pmap/mode 表 | ❌ 双重阴性：CP 启动时 runtime 构建，QEMU 不执行 CP 扫不到 |
| **`tools/fx30_cl_capture.py` 真机捕获管线** | ✅ 就绪未跑：kit 自检模拟通过（自定义 lib 全流程）、analyze 合成样本验证 |

捕获管线细节：helper lib 在 `tools/clcapture/`（WSL 构建，54752B，pin
`514c6b20...`），经 kit 服务分区通道部署，读 8 区 55 页 CP 内存（lmat/chroma
运行时表 + 描述符扫描区 + matrix/sizetable/records 对照区），analyze 离线扫
U0D 矩阵链和 gamma 签名。**下一步就是真机抓一轮**：

```powershell
python fx30.py   # 开发选项 → CL: capture
# 或： .venv/Scripts/python.exe tools/fx30_cl_capture.py capture --go --firmware-shown 6.01
```

若首轮阴性：runtime 表可能未初始化或在扫描区外，analyze 会提示，需加宽 region
重建 helper。wildcard v1.4 参考（`ramfx/`）已解密 CL 架构：sen_dma 数据表写入，
不需要 CP 代码补丁——万事俱备只欠内存地图。

## 5. 入口与工具

| 入口 | 用途 |
|---|---|
| `python fx30.py` | RAM-only 交互菜单：功能解锁（只有解锁+恢复）+ 开发选项（测试/诊断/CL 捕获，标注仅开发用） |
| `python fx30_flash.py` | 持久化修改：PDT 写入、burst/RAW 预设、Pilot SD 部署 |
| `pilot/fx30_pilot.py` | Pilot SD 卡模块管理/日志/固件核对（不装框架） |
| `tools/fx30_cl_capture.py` | CL 捕获四命令：plan/pin/capture/analyze |
| `tools/README.md` | tools/ 索引 |

`.venv` 在仓库根（pyusb+pycryptodome+libusb-package）。真机 USB 需 Zadig 驱动。

## 6. 环境纪律速查（血泪版）

- QEMU 启动前 `wsl --shutdown`；单实例；内存不足先杀旧实例（D-state 僵尸 kill -9 无效）
- 卡镜像 32KB 簇；navq 命令必须 `SHX:`+hex；SHX 里禁止 `$变量`/反引号
- busybox 有 dd/cat/ls/echo/printf/gzip/pidof；没有 head/tail/wc/strings/od/base64
- im.elf 输出在 `/tmp/im.log` 不在 console.log
- guest→host 二进制提取用 extract-mmca.py（ONLCR 逆转管线），不要内存扫描

## 7. 建议的下一步顺序

1. **真机 CL 捕获一轮**（管线就绪，风险最低的真机操作——纯读）
2. CL 内存地图确定后：stock 矩阵喂 C1 引擎 → 第一份可审查表数据
3. opengate 的 /dev/mem 路径真机探测（可先做纯读测试：`avcam rc` 是否 -40）
4. 帧率强制 UX 逆向（FX30 appFw 视频菜单枚举处理函数 xref，量级≈burst 链式分析）
5. oversample 链接部署（独立于 OG，先用原厂传感器窗口验证）

不要做：cardspeed 任何构建/测试；5.7K 进菜单；任何 flash 写入；loader。

## 8. 证据分级原则（沿用上位文档）

- **说"验证过"必须指明层级**：编译过 ≠ 加载过 ≠ QEMU 菜单出现 ≠ QEMU 功能 ≠ 真机功能 ≠ 真机出片
- QEMU 验证不了 CP 行为；无 CMOS 出不了片
- 帧证据归档进 qemu-frames/ 才作数，口头"跑过一次"不作数
