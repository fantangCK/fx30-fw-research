# FX30 6.01 机身 CP 镜像与符号索引

2026-12-29（UTC），项目基线 `c1191ab`。本次取自机身 `/cp/cpapp-b.bin`，不是升级包替代品或 CP 运行内存转储。只读，未触发快门、刷写、上传模块或修改配置。机身原件在 `pilot/local/firmware/device/fx30_601/files/cp/cpapp-b.bin`，采集凭据在 `pilot/local/firmware/manifests/fx30_601/cp_acquisition.json`。最终机身索引在 `pilot/local/analysis/cp/fx30_601/`；子目录 `stock/` 单独保存原厂索引。

## 身份与限制

17,220,776 字节；主镜像文件偏移加 `0x108000` 得镜像 VA。机内读取前、读取后、接收内容和落盘复读 SHA-256 一致：`db3a6565e77861a6bc4f485d29808869c64b076e9b406add9f7970743c7250e7`。与本机已安装状态记录吻合。

用[上游清单](../upstream/targets/fx30/patch.json)的两处原始窗口在内存副本中还原，整镜像匹配原厂 SHA-256 `2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247`。按上游窗口对照的版本为 `fc4cda0ea998e3f8a11563198415e8a20884edebf12ad052b408be8d2ea48226`。没有写出重构镜像。

| 窗口 | 文件偏移 | 镜像 VA | 长度 | 与原厂不同字节 | 与上游补丁版不同字节 |
|---|---:|---:|---:|---:|---:|
| receiver-hook | `0x359002` | `0x461002` | 4 | 4 | 0 |
| uipc-v4-handler | `0xa717b0` | `0xb797b0` | 624 | 584 | 7 |
| 上述窗口以外 | | | | 0 | 0 |

机身 handler 与[本项目已知字节](../modules/common/cp_uipc.h)一致。运行时加载、重定位、BSS 和内存补丁不在这次对比范围内。

**没有可直接导出的 ELF 链接符号表。** 全文件未检出 ELF 魔数、`.symtab`、`.dynsym`、`.strtab`、`.dynstr`、`.debug_info`、`.debug_str`、`.gnu_debuglink`。`0x5af9cc` 起的 `[CS] Symbol Info` 使用传入参数中的名称与地址打印日志，不是静态符号表。以下是从保留结构和指令中恢复的索引，不能恢复所有局部变量、源码行号或原始方法名。

## 结果与证据等级

`analysis/manifest.json` 保存各输出的 SHA-256 和统计。`analysis/symbols.sqlite3` 收录 20 张同名 TSV。数据库中 `_va` 列规范为 `0x` 加八位小写十六进制，原表列按文本保存。函数目标清除 Thumb 位并另记 `isa`，原始指针见 `raw_ptr`。

| 数据 | 实测与限制 |
|---|---|
| `tables_exidx_ranges`、`tables_exidx` | 2 段合计 35,217 条异常展开区间。主表 `[0xf701d8,0xfb4920)` 35,049 条，`0x5d1304` 装入上下界；另有 `[0xfc6f2c,0xfc746c)` 168 条，位于 `0xfb5000` 起的独立 ARM 向量块。后者由向量布局、7 个外置描述符、末项和块内 `+0x208` 的相对结束值 `0x1246c` 交叉核对。第二段只用镜像坐标，不假设真机执行基址。区间可能包含多个函数、片段或结束标记。 |
| `rtti_types`、`rtti_bases` | 2,530 个类类型描述符（2,513 个不同原始名称），全部可反修饰；772 个 class、1,596 个 si、162 个 vmi。直接继承 1,839 条，其中虚继承 4 条。`Camera::` 1,052 条，`Camera::Capture::` 22 条。以描述符地址区分同名类型。 |
| `rtti_vtables`、`rtti_slots`、`rtti_secondary_bases`、`rtti_other_refs` | 2,167 个有结构依据的虚表地址点，另有 2 个全空构造表候选。17,116 个槽位含 14 个空槽、254 个纯虚桩槽，12,101 个不同非空目标；28 个次级地址点均有可匹配的基类路径。保留 11 个未接受引用。槽边界是推断，不覆盖无 RTTI 的类。 |
| `tables_arrays`、`tables_functions`、`tables_refs` | 57 张有下标检查和间接调用证据的表，9,910 个目标；另有 397 段地址排序候选、8,012 个槽位，后者不作确定入口。共记录 227 组表地址装入指令。 |
| `tables_named` | 56 张命令/说明表，均有表地址装入证据。2,518 条记录中 2,141 条带非空回调，对应 2,114 个不同目标。命令标签不等同于 C 函数名。 |
| `literals`、`names_strings`、`names_pointers`、`names_xrefs`、`names_candidates` | 至少 4 个可打印字符、NUL 结束的 ASCII 片段 45,525 条，UTF-16LE 的 ASCII 子集 263 条；不是完整多语言资源解码。26,976 条分类文本，40,731 个指令引用候选，5,507 个数据指针候选。12,527 条推断名称关联覆盖 5,110 个入口，其中 4,237 个与展开区间起点重合。字符串可能说的是被调函数或字段，不能自动重命名。 |
| `calls_functions`、`calls_xrefs` | 75,836 个入口候选，覆盖 74,324 个 Thumb 与 1,512 个 ARM。234,341 个直接调用点候选，其中控制流追踪 227,031、补充扫描 7,310。`flow_root_va` 是首先到达调用点的分析起点，不保证是所属函数；`local_scan` 不猜调用者。间接调用、尾跳不计入直接调用。 |
| `function_index` | 按地址和 ISA 合并得 78,508 条，含仅来自地址排序表的 2,672 条弱候选。各集合有重叠，不能相加。保留类、命令、推断名称与来源，不指定唯一函数名。 |

## 照片预拍核对

`0x427282 → 0x42c6a4` 对应 `GetRawUnitType_BurstCap`，`0x42ab08 → 0xa6ff04`、`0xa6ff28 → 0x4b6680` 的最后一个入口关联 `AsyncGetUnitMaxMemNumber`。`Camera::RawMemManager::MemoryQueueModule::MemoryQueue` 名称地址 `0xc13d40`、类型描述符 `0xd9c478`、虚表地址点 `0xd9c470`，不能互换。未检出 `timeshift/time_shift/precapture/pre_capture` 的 ASCII 拼写，不能以此断言不存在等价行为。未验证预拍、DMM 可用帧数或活动对象。参见[原厂流程取证](../modules/precapture/still-cp-static.md)。

```sql
SELECT va, isa, sources, candidate_names, exact_exidx_start FROM function_index
WHERE candidate_names LIKE '%RawUnitType%' OR candidate_names LIKE '%UnitMaxMem%';
SELECT site_va, flow_root_va, method FROM calls_xrefs WHERE target_va='0x004b6680';
SELECT name, address_point_va, slot_index, function_va FROM rtti_slots
WHERE name LIKE '%RawMemManager%' OR name LIKE '%DmmInterface%';
```

## 复现

Python 3.10+、Capstone 5；本次 `c++filt` 在 PATH 中，缺失则保留原名。仅对已知 SHA-256 允许整套分析。读取机身文件时需已授权的 SDB SHELL 和环境变量 `SDB_TOKEN`，不要把凭据写入代码或日志。每块先核对 STBY，遇错误停止，不自动重试。离线分析不连接设备，结果目录必须新建。

```powershell
# 离线核对已迁移原件；不要覆盖既有索引。
$env:FX30_CP_DIR = (Resolve-Path 'pilot/local/firmware/device/fx30_601/files/cp').Path
$env:FX30_CP_ACQUISITION = (Resolve-Path 'pilot/local/firmware/manifests/fx30_601/cp_acquisition.json').Path
$env:FX30_CP_ANALYSIS = (Resolve-Path 'pilot/local/analysis/cp/fx30_601').Path
# 可选重建到独立目录：
# $run = python -B pilot/tools/local_paths.py analysis cp fx30_601 rebuild --run
# python -B pilot/tools/cp_symbols.py "$env:FX30_CP_DIR/cpapp-b.bin" "$run/index"
Push-Location pilot/tools
try { python -B -m unittest tests.test_cp_symbols tests.test_photo_read_sdb tests.test_photo_ap_static } finally { Pop-Location }
```

保存后验证了机内和本地哈希、窗口以外一致性、全部导出文件哈希、SQLite 完整性、全部直接调用点机器码和表槽指针。照片流程 130 个已知直接调用命中，7 个已知尾跳未误收。字节一致不保证候选语义或反汇编全部正确。
