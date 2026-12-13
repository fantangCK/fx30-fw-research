# Project Wildcard 原生菜单与 FX30 6.01 移植

上游对照为仓库内的 Project Wildcard a6700 v2.00，提交 `87605a3ab6db1147ef328107d0e9024d75d9814d`。FX30 对照为现有 RAMFX。菜单显示、功能生效和载荷装入是三个独立验收点。

## Wildcard 如何使用索尼原生菜单

1. **复用模板。** `install_og_menu_ui()` 校验原厂 GOT 指针、各目标组的行数及空行。它复制菜单表、页面表、访问器虚表和几种描述符，构造 Wild Shooting、Wild Looks、Wild Setup 的父项与子项。
2. **注册和发布。** 使用固件自己的插入函数把描述符注册进非设置项红黑树。按钮和文字处理先就位，然后发布克隆的页面表，最后替换菜单表指针。GOT 写入有旧指针检查和写后读回，发生在相机应用的进程映射中。
3. **继续使用原厂渲染和控制器。** 自定义 RID 经 `TextSprite::setString` 转为字符串，名单外的 RID 交回原处理。确认与返回由原厂列表控制器发起，钩子按当前页面和行处理 Wildcard 的动作；文字也可随功能状态更新。

源码见 [菜单安装与发布](../reference/wildcard/src/a6700_og_menu_ram.c#L2376) 和 [RID 文本分派](../reference/wildcard/src/a6700_og_menu_ram.c#L2052)。

## FX30 已有对应实现

| 环节 | FX30 6.01 的实现 |
| --- | --- |
| 描述符查找 | FX30 使用 `gid` 索引的指针数组，另有并行状态表，只覆盖 `0x4b8` 个槽。RAMFX 用原厂范围内的空非设置槽 `0x4b7`，复用列表的行 token。a6700 的 `0x535/0x537/0x539` 超出 FX30 状态表范围。 |
| 原生页面 | 复用原厂 `0x276` 列表工厂，并包装视图、控制器和设置展示逻辑。列表在分类与行页间切换时按位置更新内容。 |
| 发布 | 校验组头、空行、页面工厂、虚表、GOT 和原厂 RID。初始化描述符和依赖后，填入 `Operation Customize` 的空行，最后用原子存储把可见行数从 12 改为 13。 |
| 安装时机 | 预加载模块在 `im.elf` 解析 `Application_System_Init` 时执行安装。服务模块不再依赖该事件：在运行中的 `im.elf` 内从 `/proc/self/maps` 定位 appFw，按固定偏移验证锚点并直接安装。 |

当前实现见 [native-menu.c](modules/menu/native-menu.c#L621) 和 [FX30 菜单结构](menu-investigation.md)。

## 菜单内存与功能状态

- **菜单本身在 AP 进程内存。** 标签、描述符、页面工厂和按键分派随该进程的生命周期结束。FX30 的 RAW/Burst 动作调用原厂 setter，设置可能走原厂保存路径，需要单独归位并验证。
- **Creative Look 实际成像在 CP。** Wildcard 的切包通过 DMA 改写并读回 CP 的描述符、Gamma、Chroma、Lmat 和稀疏索引。FX30 已有 Lmat 和索引证据，切包的上机验证还需要 FX30 自身活动槽、数据及刷新时机。QEMU 中显示新标签或读回系数只覆盖各自的验证点。[Wildcard 色彩引擎](../reference/wildcard/src/a6700_looks_pack_ram.c#L641) · [FX30 色彩取证](evidence/cl1-cpapp-recon.md)
- **OG/超采分别验收。** RAMFX 的菜单和 AP 参数读回属于本线，录制引擎和样片按独立 Pilot 记录验收。[RAMFX 交接](RAMFX-HANDOFF.md)

## 真机入口查证

- **同机型、同固件已有一次性 USB 服务载荷实证。** 上游记录核对了 FX30 6.01 的固件版本和历史实机执行。公开 Open Gate 套件另有 6.01 实拍记录。服务会话会暂存文件，完成后清理，记录中的功能补丁作用于 RAM。[FX30 上游取证](../reference/fx30-qemu/report/2026-11-04-fx30-libjit-wbi/README.md) · [6.01 真机测试](https://github.com/ArcaneLantern/fx30-open-gate-test/issues/24)
- **服务载荷已实现晚期装入与驻留。** 构造器校验进程名、appFw 映射和固定锚点；安装前先对自身路径再次 `dlopen`，成功安装后再取得 `RTLD_NODELETE` 引用。外层服务加载器随后的一次 `dlclose` 不再决定菜单回调寿命。
- **暖启动是独立变量。** FX30 上游记录显示 WBI 中包含旧 AP 页面。即使进程或设备重启，也要用实际映射和模块自身日志确认新模块已被消费。ZV-E10 已有因暖启动恢复而跳过预加载的公开个案，该机的结论只作旁证。[ZV-E10 暖启动个案](https://github.com/nolan2628/ZVE10-Plugin/issues/5)

## 真机首轮验证

**当前交付状态。** [ramfx-menu.so](prebuilt/fx30-6.01/ramfx-menu.so) 已是服务模式载荷，SHA-256 `5688d31cabc6f41e9521326eb39bb1db777afad2c0c078fcd19140f7fcb1936e`，38024 字节，所需 GLIBC 符号版本最高为 2.17。`tools/fx30_ramfx_menu.py` 复用 CT1/CT6 认证、guard、单次写入、同会话删除和结果回读；`python fx30.py load-ramfx --dry-run` 只做离线校验，真机执行必须显式 `--go --firmware-shown 6.01`。

严格零 flash 写入仍不可能：服务通道必须把载荷临时写成 `/tmp/jiritsu/libJit.so`，该路径在服务分区 flash 上；runner 会在同会话删除并识别中断残留，但不能改变这次临时写入的事实。菜单、hook 和 puremem 监视线程本身都在 `im.elf` RAM 中。

| 步骤 | 通过条件 |
| --- | --- |
| 固件和会话身份 | 确认 ILME-FX30 6.01。对原厂 `appFw.so` 运行 `python ramfx/tools/inspect-menu.py PATH_TO_APPFW`，接受原厂哈希和菜单锚点。 |
| 首次安装 | 服务结果文件报告 `install PUBLISHED`、`pin self-reference+nodelete`、`process im.elf`。遇到 `REJECTED` 保留完整 reason。 |
| 菜单导航 | Setup → Operation Customize 中出现 RAMFX。进入 RAW Settings 和 Burst Settings，用上下键、MENU 和 LEFT 导航，检查退出、重进及相邻原厂菜单。首轮只打开子页和移动高亮。 |
| 恢复对照 | 结束临时加载会话并冷启动，确认 RAMFX 入口消失，原厂菜单正常，基线设置一致。 |
| 后续功能 | 菜单通过后，RAW/Burst 每次仅验一项。记录切换前和读回值，恢复原值，再以 ARW 样片或实测连拍验收。 |

既有 QEMU 证据覆盖入口、进入、返回、重进，以及 RAW `5→1→0→5` 和部分 Burst 档位读回。2026-12-13 新增两项决定性 QEMU 证据：`--native-menu-late` 在 `Application_System_Init` 20 秒后发布，菜单仍可进入并处理事件；`--service-qemu` 对真实服务载荷执行 `dlopen`→constructor→外层 `dlclose`，结果 `install=PUBLISHED pin=self-reference+nodelete`，外层关闭后仍能进入列表并到达 `VIEW_READY`。这验证了晚期发布和 `dlclose` 后回调存续。日志见 [晚期发布](evidence/native-menu-late-imlog.txt) 与 [服务生命周期](evidence/service-qemu-dlclose-imlog.txt)。用户随后报告一次真机 USB 服务导入成功；该报告尚未以仓库内 manifest、画面照片或逐项功能验收独立复核。
