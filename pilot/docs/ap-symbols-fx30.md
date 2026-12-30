# FX30 6.01 原厂 AP、MP、内核与 CP 符号总库

基线 `c1191ab`，工作树有其他未提交修改；本轮只分析已有的本地文件，不连接机身、不执行固件、不改系统配置或快照。使用 `pilot/local/analysis/ap/fx30_601/` 作为最终结果，`pilot/local/analysis/cp/fx30_601/stock/` 是原厂 CP 的独立明细。两者都在 Git 忽略区。总库不依赖同目录的原件或其他数据库。

## 从哪里开始

- [symbols.sqlite3](../local/analysis/ap/fx30_601/symbols.sqlite3)：50 张表和查询视图。`inventory` 查各对象覆盖，`name_search` 查定义、内核、类型、设置、候选和 CP 命令；`function_map` 查代码地址。不要把候选与原厂命名混为一谈。
- [objects.tsv](../local/analysis/ap/fx30_601/objects.tsv) 按内容列出对象、哈希与各项数量；[files.tsv](../local/analysis/ap/fx30_601/files.tsv) 保留所有路径、重复对象、符号链接及容器。路径中的 `@0x...` 是嵌入对象在父文件中的偏移。
- [elf_symbols.tsv](../local/analysis/ap/fx30_601/elf_symbols.tsv) 保留表名、序号、原名、反修饰、绑定、类型、节、原始值、文件偏移、版本、需要的库等；[function_index.tsv](../local/analysis/ap/fx30_601/function_index.tsv) 是异构入口合并表，列出文件偏移、镜像 VA 和来源。另有 `appFw_functions.tsv`、`im_functions.tsv`、`libmpr_functions.tsv`、`av-cam_functions.tsv`。
- [manifest.json](../local/analysis/ap/fx30_601/manifest.json)：来源、统计、逐个导出的 SQL 和 SHA-256。TSV 是 UTF-8，使用 Python csv 的制表符分隔和双引号转义，日志中可含换行。`direct_calls.tsv` 和 `relocations.tsv` 均超过 Excel 单表行数，建议直接查库。

Windows 仓库根目录，无需安装第三方 Python 包：

```powershell
python -B pilot/tools/ap_symbols_query.py sequence_touch_tracking
python -B pilot/tools/ap_symbols_query.py TrackingData --view elf --path dataflow
python -B pilot/tools/ap_symbols_query.py tracking --view settings --limit -1
python -B pilot/tools/ap_symbols_query.py ImageParam --view classes --path av-cam
python -B pilot/tools/ap_symbols_query.py _loadDictionary --path cpapp-b
python -B pilot/tools/ap_symbols_query.py CAMERA_SCN --view files
```

默认 50 行，`--limit -1` 不截断。`--view` 还支持 `strings`、`debug`。`classes` 返回有槽的 AArch64 类，全部 RTTI（包括无虚表及 CP）在默认 names 视图。`--path` 按对象主路径筛选，别名先查 files。默认检索是字面子串，ASCII 大小写不敏感。带 `candidate:` 的名称不属于已证明的函数签名。

## 输入、覆盖和证据等级

输入是本机已解包的 `qemu/firmware/fdat.bin`，SHA-256 `cf203c1384d90e3621cb30830123105b347d84690f00fe4d86973942debcecdc`，头部型号 `0x11030082`、6.01、region 0。用独立的 WSL ext4 临时目录重新展开，不读取 QEMU 的运行根目录。扫描范围包括：FDAT 的更新器 SquashFS、更新 tar、NOR 嵌套 tar、`nflasha3` 的 system、`nflasha7` 的 root、`nflasha8` 的 cp、`nflasha15` 的 usr，以及 system 里的另一份 initrd。root 与 initrd 镜像哈希不同，分别展开。`nflasha5` 是 WBI2，仅做文件清单和哈希，不作为磁盘 ELF 集或运行内存解析。

4,535 条路径记录，含 227 个链接、6 个容器和 3 个嵌入对象。按内容去重得到 590 个核心对象：587 个有节表的 AArch64 ELF（380 DYN、82 EXEC、125 REL）和内核、av-cam、原厂 CP。嵌入 ELF 位于 `system/vmlinux.bin@0x436000` 及 `libInfraCryptCore.so`、`libInfraSKD.so` 各自的 `@0x350438`，对象地址重新从各自文件起点计算。非 ELF 附件保留清单，`asset_scan` 只扫描 `.bin/.tlv/.dat` 和 usr/lib 下相应资产的 ASCII 片段；私有编解码/外设固件、字典、UI 资源、WBI、运行时动态对象等没有被解释为完整符号表。不是当前机身所有分区的转储。

| 模块 | 原始 ELF 行 | 入口候选 | 类 RTTI | 虚表候选 | 槽候选 | 直接调用点候选 |
|---|---:|---:|---:|---:|---:|---:|
| usr/lib/appFw.so | 804 | 315,842 | 7,200 | 42,370 | 117,314 | 866,906 |
| usr/bin/im.elf | 97 | 251 | 5 | 2 | 10 | 623 |
| usr/lib/libmpr.so | 3,900 | 13,349 | 0 | 0 | 0 | 46,487 |
| system/av-cam.bin | — | 44,801 | 1,367 | 1,214 | 6,891 | 62,139 |
| system/vmlinux.bin | — | 23,017 | — | — | — | 76,611 |
| cp/cpapp-b.bin 原厂 | — | 78,504 | 2,530 | 2,169 | 17,116 | 234,335 |
| 总计（含其余 ELF） | 230,675 | 711,268 | 14,040 | 48,351 | 161,610 | 2,082,009 |

**原始记录**：462 张 `.dynsym` 共 123,524 条，183 张 `.symtab` 共 107,151 条，包括索引零、空名、节、本地、未定义、同址别名和重复定义，不按名称去重。98,611 条为有名、已定义的 `STT_FUNC` 行，非独立函数数。另有 1,298,270 条 RELA、61,302 个与 JUMP_SLOT 匹配的 PLT 桩、58 个含 DWARF 的对象（522,766 条带名字/链接名/low_pc 的 DIE、301,809 条行程序状态；不等于完整类型和变量位置重建）。`appFw.so` 没有 `.symtab`，804 行动态符号中唯一有名的本地定义是 `Application_System_Init`，VA `0x16ef760`。其余不能靠导出表直接命名。原厂 `appFw.so` SHA-256 `72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883`。

**内核**：`vmlinux.bin` 为 4.9.337-scel+，SHA-256 `6c47049aff99bac2fcab2f43566a5ea26321b153d7e123bdc414e43a773d184c`。相对偏移表 `0x482500`、基址 `0x4aaa00`、计数 `0x4aab00`、压缩名 `0x4aac00`、标记 `0x521d00`、词典 `0x522300`、索引 `0x522700`。恢复 41,265 条 kallsyms，核对每 256 条标记、地址有序性、名称终点、`_text` 和 `_end`。含数据、BSS 和同址标签，不能视为等量函数。原始值相对 `0xffffff8008080000`，越过文件尾不填文件偏移。

**结构/弱候选**：AArch64 以原始符号、DWARF 子程序、展开表索引、指向代码的指针、虚槽、PLT、直接 BL、栈帧特征等按 `(obj,off)` 合并。`function_index.exact_names` 非空的有 112,118 个地址，其余可用 `sources`、虚类或日志追查，不填造原名。`frame_candidate` 可位于函数内部，`pointer` 也可能只是跳转表。`calls_xrefs` 不含寄存器间接调用、普通 B 尾跳；33,617 条未定本地目标的 CALL26 保留符号，不假设驱动加载地址。字符串证据以至少 4 个可打印字符和 NUL 为主，查 ADR、短窗口 ADRP+ADD/LDR、指针及模块重定位，不等同完整数据流。`nearest_entry_off` 是同代码段向前 4 KiB 内的最近候选，短门控序言的栈帧会被降权。`qualified` 也可能是日志提到的别的函数或类型；`source` 只是文件名。

**地址**：`*_off` 是各对象内整数文件偏移；`function_map` 另给十六进制 `file_offset`、`image_va`。ELF 按 PT_LOAD 转换，DYN 运行地址还要考虑装载偏移。ET_REL 的 `value_hex` 是节内值，必须带节，`image_va` 留空。TLS、ABS 和无文件内容的符号不作普通文件定位。`appFw.so` 数据段不能一律 VA=文件偏移。`av-cam.bin` 的指针基址 `0xffffffc001000000`，代码扫描区间 `[0x58,0x30a1a4)` 是本版估计；RTTI 元虚表地址点文件偏移 `0x38aa18 / 0x38ad70 / 0x38aab0`。连续指针不一定全是虚函数：MP 有 454 个同族事件模板表连续 4 槽；对 31 段接着长分发表的同族表按 4 槽截断，另 14 段过长表以 64 槽保守截断。29,294 个尾部指针仍在 `pointers`，详见 `ambiguous_runs`，不能保证真实槽边界。RTTI 只解析有相应类描述符的部分，未恢复所有类型。

**CP**：另从原厂 `2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247` 生成原厂库。此前 [机身版](cp-symbols-fx30.md) 是另一哈希的 78,508 条，不合并。原厂主镜像基址 `0x108000`，保留 CP 原有 ISA、虚表、命令、候选强度和展开信息。总库中以 `cp_` 前缀保留这 20 张原表；`function_map` 和 `inventory` 已计入 CP，不要再次相加。`direct_calls`、`virtual_methods`、`string_evidence` 等为非 CP 侧，CP 查 `cp_calls_xrefs`、`cp_rtti_slots`、`cp_names_xrefs` 等。CP 独立 TSV 在 `pilot/local/analysis/cp/fx30_601/stock/`。

## AF 专题复核

[focus_evidence.tsv](../local/analysis/ap/fx30_601/focus_evidence.tsv) 是从全库取的 1,519 条关键词线索，包含跨组件同名、日志及非 AF 命中；不是识别模型清单。下列地址均来自本版本静态证据。

1. AP `model::sequence_touch_tracking` 的 RTTI 文件偏移 `0x46e7810`，虚表地址点偏移 `0x46e7838`，槽 2 文件偏移 `0x46e7848`，目标 `.text` VA `0x2dcd004`。其内部引用 `virtual void model::sequence_touch_tracking::run()`，前 4 条指令先判断状态，`0x2dcd014` 才保存栈帧。尾跳 `0x2dcd0bc → 0x2dcccb8`、`0x2dcd0c0 → 0x2dccd88` 分别与 `touch_tracking_off()`、`touch_tracking_on()` 签名字符串对应。它们是内部实现候选，不是导出 API。
2. `dataflowInfraFramework.so` 有 104 条已定义的 FaceInfo/FocusInfo 函数行。原厂 `FaceInfo::SetData_TrackingData` / `GetData_TrackingData`（VA `0x35ec8` / `0x35ed8`）入参类型 `DataflowInfra_StdYc::PIN_YC_SUBJECT_DATA*`，机器码显示在对象 `+0x134` 与参数间拷贝 16 字节。`FocusInfo` 的 TrackingStatus 存取（`0x39278` / `0x39280`）为 `+0x155` 的 1 字节。只证明元数据传输，不证明有接管 AF 的控制语义，也没解出 16 字节各字段含义。
3. 复用 `photo_ap_static.audit()` 核对设置表，5,407 个设置名中 3,765 个有匹配的存储描述。`0x751 / 0x756` 是触摸跟踪开关/状态名，`0xf7c–0xf7e` 是触控板移动状态与起始 X、Y 名。`0x654–0x65c` 是昆虫、汽车/列车、飞机各 3 个设置，均有 4 字节描述；另见 `process_EVENT_REMOTE_TRACKING_SENSITIVITY_CAR_TRAIN` 签名。CP 的已提取 ASCII 文本未命中 `car_train`、`insect`。**共用 AP 设置和远程事件名不能证明本机 CP 有对应识别模型，或该功能已启用**。这里的 model 表是应用状态，不是神经网络权重。

```sql
SELECT path, symbols, function_index, rtti_types FROM inventory ORDER BY function_index DESC;
SELECT path, table_name, state, value_hex, demangled FROM elf_symbols
 WHERE demangled LIKE '%TrackingData%' AND path LIKE '%dataflow%';
SELECT * FROM function_map WHERE path='usr/lib/appFw.so' AND image_va='0x2dcd004';
SELECT * FROM virtual_methods WHERE class_name='model::sequence_touch_tracking';
SELECT * FROM direct_calls WHERE path='usr/lib/appFw.so' AND target_off=0x2dcd004;
SELECT * FROM cp_function_index WHERE candidate_names LIKE '%TrackInit%';
```

## 复现和验证

WSL Ubuntu 原生 ext4，Python 3.12、`debugfs`、`unsquashfs`、GNU `readelf`/`c++filt`、pyelftools 0.30。CP 分析另需 Capstone 5，可在 Windows 用下述已核对哈希的本地原件运行，不覆盖任何现有结果。所有脚本只针对已固定的 6.01 输入。工作目录和输出必须新建；不要把原件、TSV 或 SQLite 提交到仓库。

```powershell
# Windows 仓库根目录；已有 cp-stock 时无需重跑
python -B pilot/tools/cp_symbols.py qemu/workspace/archive-2026-12/cpapp-b-stock.bin pilot/local/analysis/cp/fx30_601/stock
```

```bash
# WSL，仓库根目录。TMP 取全新目录；以下命令不启动 QEMU。
set -eu
TMP=$(mktemp -d /var/tmp/fx30-ap601-XXXXXXXX)
T=pilot/tools
python3 -B "$T/ap_symbols_stage.py" qemu/firmware/fdat.bin "$TMP/raw" /root/fx30/fx30-qemu/runtime/analysis/fx30_import.py
python3 -B "$T/ap_symbols_catalog.py" "$TMP/raw" "$TMP/catalog"
python3 -B "$T/ap_symbols.py" "$TMP/raw" "$TMP/catalog" pilot/local/analysis/cp/fx30_601/stock "$TMP/index"
python3 -B "$T/ap_symbols_export.py" "$TMP/raw" "$TMP/index" "$TMP/analysis"
```

```powershell
$env:FX30_STOCK_DB=(Resolve-Path pilot/local/analysis/ap/fx30_601/symbols.sqlite3).Path
Push-Location pilot/tools
try { python -B -m unittest tests.test_ap_symbols tests.test_photo_ap_static } finally { Pop-Location }
```

本次检查：645 张原始表逐表对照 `readelf -Ws` 数量，230,675 行原名和 ELF 字段逐条对照二进制。AArch64 复核 BL 编码及非重定位目标、槽位算术和 MP 指针，CP 核对直接调用点机器码、槽位原值。核对 PLT/GOT、关联记录、SQLite `integrity_check`。复制到 Windows 后复读 33 个产物哈希、31 份 TSV 行列与导出 SQL，15 项测试通过。总库 SHA-256 `da013b8fa1b03868d48f646c593bf218b8cb56834cfbc944dd521ac1783ce0e8`。校验通过不等于语义或可达性已验证；未做相机运行、WBI 恢复、对焦控制或实拍验证。
