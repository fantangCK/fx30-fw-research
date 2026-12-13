# FX30 RAMFX：原厂菜单与第三方直调 QEMU 实验
结论：RAMFX 五档设置已取得 getter 证据。Sony 原厂 Drive Mode 的 stock 选择器不枚举连续拍摄；没有验证原厂 RAW 或连拍的运行时解锁。

## QEMU 运行与源
WSL analysis 根为 /root/fx30/fx30-qemu/runtime/analysis。各 run 位于 menu-runs/：
- ramfx-native-20261213-151338-brRT：续接旧 Hi+。old-imlog-000.txt 是 guest /tmp/im.log 的过滤提取。getter before=0/0 → requested=1/0 → after=1/0。旧会话唤醒未得到可操作画面，恢复未确认。
- ramfx-native-20261213-164041-Fy9j：独立 RAMFX 直调；节能设置 Off（10-new-state.png）。
- ramfx-native-20261213-165144-M65l：独立原厂 Drive picker 对照；最后截图全黑，本次没有再启动成功的 run。
- 原厂固件库：/root/fx30/fx30-qemu/runtime/analysis/ui-originals/appFw.so；SHA-256 72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883。三次实际运行的 initrd 内副本均通过 cpio → SHA-256 对照。
- Git HEAD 3c7afce195e07b94acc3da9ef8158f080ca22769；未修改工作树源代码。原先未跟踪 tools/adc14/state.json 原样保留。

## 路径 A：RAMFX Burst Settings
所有数值为 drive/speed。来自 new-imlog.txt，setter 在调用处按 void 使用；没有可报告的原厂返回状态。Single requested=0/4 的 4 是项目选项编号，不是 speed 请求；Single 不写 speed。

| 档位 | 确认前 → 请求 → 立即 getter | 重进截图 |
|---|---|---|
| Hi+ | 0/0 → 1/0 → 1/0 | 15-hiplus-reenter.png |
| Hi | 0/0 → 1/1 → 1/1 | 21-hi-retry.png |
| Mid | 1/0 → 1/2 → 1/2 | 17-mid-reenter.png |
| Lo | 1/2 → 1/3 → 1/3 | 18-lo-reenter.png |
| Single | 1/0 → 0/不写速度 → 0/0 | 20-single-restored.png |

第一次 Hi 尝试高亮 Hi，但日志显示实际确认 slot=0/value=0（16-hi-reenter.png）；先移到别行再回 Hi 后，confirm slot=1/value=1。先恢复 speed=0，再恢复 drive=0，第一次完整回到基线 0/0（19、20）。重试 Hi 后再恢复 speed=0，然后 DOWN 释放不被消费、touch 不响应、HTTP 429，最后为 1/0（new-state.txt、nav-after-429.txt），未完成第二次 Single 恢复。不是把重启后的 Single 当成本次同会话恢复。UI 等待记录没有定位卡住的根因。

## 路径 B：原厂 Drive Mode
32/33/34 系列截图：Drive Mode 入口和 Single Shooting 可见；完整轮转为 Single → Self-timer(Single) → Single Bracket → White Balance Bracket → DRO Bracket → Single。无 Continuous Shooting 或四个速度。没有确认其它拍摄档位，因此无原厂隐藏档 setter 证据。
静态反汇编和行结构：0x421 的 item1（ELF VA 0x4325d90）已有速度子表 0x4383280；FX30 产品列 7 的字节 0x4325db2 为 00（运行读取一致），四个子档各另有产品列。整参数 0x666 支持源 0x37e0cd4 与 Drive value=1 的支持源 0x37a963c 也分别为 0。可见性不是可用性；速度回调另外读取 0x8321721..0x8321724，本轮基线四字节均为 01。单独改显示字节的实验第一次被身份前置检查挡住，重试时 guest dd 参数不被支持，目标字节确认仍为 00。没有验证运行时如何让规则重新计算；没有改全局判断、回调或 inhibition。drive-visibility.py 的非截断传输修订尚未在 QEMU 目标上运行，不是已验证补丁。

## RAW
历史同会话：15 处 RAM 读回 Stock→Three RAW types→Stock，但原厂 File Type 父行确认 disabled、重进相同。见 [RAW 运行时记录](history/rawgate-qemu/verification.txt) 和 [disabled 截图](history/rawgate-qemu/runtime-raw-options.png)。原始 RAW 文件类型选择器没有通过当次 Runtime ON；历史只证明 RAM 15 字节恢复，未证明当时改过的 File Format 或卸载后的原厂菜单行为。
历史 RAMFX 直调（非原厂菜单）：[历史 RAW setter 日志](history/i1-r1-r2-Cpi9-imlog.txt) 的 getter 序列 5→1→0→5，分别是 Compressed、Lossless、Uncompressed、Compressed。不是本轮重测。
本轮静态复查：0x295f20c 从运行时支持映射 0x8e2bec8 查键并读取 node+12，非每次直接读静态表；现有构造器反汇编记录显示 0x29602b0 导入 8 字节记录，RAW 0x387 与 speed 0x666 属于同一源表范围。本轮对照只读到原厂 0x387 当前值 5 和已置位的 validity 字节，未跟踪实际 disabled 确认时使用的参数槽、映射节点及调用链；初始化派生状态是有证据的候选，不是已闭环的 RAW 根因。

## 复跑
1. 不重启仍可操作的实例。仅在需要新独立 run 时，Windows 运行 wsl --shutdown，等待至少 10 秒，确认只有新的单实例；Ubuntu root 运行项目 ramfx/start.sh --native-menu --still-mode --web --power-save-off，核对 Power Save Start Time=Off 和 initrd 内 appFw 的 SHA-256。
2. 用 probe.py RUN state 记录真实基线。Web 控制台 Setup → Operation Customize → RAMFX → Burst Settings；按档操作，每次实际移到目标行再 ENTER，退出重进核对星号。用 probe.py RUN imlog 对照 confirm slot 和 before/requested/after。先恢复原 speed，再恢复原 drive，分别复读；拒收 429 或不可消费的释放事件。
3. 原厂对照另进 Shooting → Drive Mode → Drive Mode，DOWN 循环并 MENU 退出。未闭环的候选写入不作为复跑验收。若后续执行单行验证，先定位确切 run、原值、应用 PID，ON 后读取，再 OFF 并比对原字节与原厂菜单。
4. 不据此宣称真机 CMOS、ARW 编码、传感器读出、帧率或 0x1100 联动已验证。


归档包含本轮报告、脚本、验证记录、截图及原有对照证据。本机路径已用占位符规范化；公开文件的 SHA-256 见 manifest.json（历史记录内的哈希仍指原始材料）。不包含固件、磁盘镜像或设备状态文件。
