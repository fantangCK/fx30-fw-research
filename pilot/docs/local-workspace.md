# Pilot 本地工作区

`pilot/local/` 全部忽略；新检出无需复制固件、建空目录或恢复迁移清单。先检查本机已有材料、活动进程和其他会话。正式代码在 `pilot/modules/` 和 `pilot/tools/`，不要在私有区维护第二份源码。

## 先确定归属，再创建

| `local/` 下的路径 | 用途 |
|---|---|
| `firmware/{stock,device}/fx30_601/`、`firmware/manifests/` | 原厂和机身绝不混放；快照以 `files.tsv` 的 `local` 列定位，大小写冲突件保留 `case-variants/`，采集记录独立保存 |
| `analysis/{ap,cp}/fx30_601/` | 原厂 AP 综合库（含 MP）与机身 CP 库，均为 `symbols.sqlite3`。原厂 CP 表单独在 `cp/fx30_601/stock/`。跨模块报告用 `analysis/reports/` |
| `modules/<module>/` | 按需用 `research`、`host`、`tests`、`fixtures`、`dependencies`、`lab`、`results`、`packages`、`releases`，不按日期或对话另开模块 |
| `build/{current,legacy,packages,dependencies,staging}/` | 工作构建、历史对照、包、依赖、暂存。`device/sync/device` 是同步暂存，不代表已部署或最新 |
| `device/{flash,state,backups,calibration,deployment,sync}/` | 保持计划、前像、状态、校准和回读关系。活动 AP 计划由 `active-plan.json` 选择；旧计划保留原名，新计划为 `ap_plans/run_NNN/ap_plan_NNN`，新日志在 `logs/flash/run_NNN/` |
| `evidence/`、`logs/`、`tools/` | 截图、测量与验证；按类别分开的日志；本机专用 SDB、分析、测试和维护入口 |
| `archive/{modules,experiments,releases,migration}/` | 按版本或主题保存旧材料。只读追溯，不直接执行归档部署脚本 |
| `temp/{build,extraction,tests}/` | 仅任务自有临时文件。7 天以上需人工核对占用和引用；30 天以上构建只列复核候选，不据此删除 |

## 创建和并发

在 `pilot/tools/` 脚本中导入 `local_paths`（包导入时用 `from . import local_paths`）。读取用 `checked`，不自动创建。只传单个命名组件，不拼接不可信路径或使用 `..`。新目录与自有文件使用小写英文 snake_case；保留内部协议名、原厂及第三方文件名。不要在根目录放 ZIP、日志、快捷方式或二进制。

```python
import local_paths as paths

index = paths.checked('analysis', 'cp', 'fx30_601') / 'symbols.sqlite3'
with paths.temporary_dir('usbssd', 'detect') as stage:
    # 临时文件写入 stage；只在结果通过验证后发布。
    result = paths.experiment_dir('usbssd', 'host_detection')
    with (result / 'manifest.json').open('x', encoding='utf-8') as f:
        f.write('{}\n')  # 实际任务记录来源、时间、版本、摘要和验证结论
```

Shell / PowerShell 从仓库根调用同一入口，输出绝对目录。默认只查询，`--mkdir` 复用业务父目录，`--run` 通过独占 mkdir 分配新编号。不要自行先数目录再写，不要复用失败任务的编号。

```text
python -B pilot/tools/local_paths.py modules usbssd results host_detection --run
python -B pilot/tools/local_paths.py device deployment usbssd v0_5_7 --run
python -B pilot/tools/local_paths.py analysis ap fx30_601
```

`backup_dir`、`deployment_dir` 接受 `0.5.7` 或 `v0_5_7`，每次保留独立结果。`firmware_dir`、`analysis_dir` 接受 `fx30`、`6.01`。`module_dir`、`build_dir`、`archive_dir`、`log_dir` 返回可复用父目录，不意味着可以覆盖文件。外部 SDK、WSL 原生构建沙箱按各自工具链要求运行，输出回本仓库时仍须遵守上述分类。

## 验证和交接

```text
python -B pilot/tools/check_local_layout.py --strict
python -B pilot/tools/check_local_layout.py --report
python -B -m unittest discover -s pilot/tools -p test_local_*.py
bash pilot/modules/tests/run.sh
```

检查器不删除文件，不跟随链接。默认列出问题，`--report` 将详细 JSON 输出到标准输出，`--strict` 对未批准项返回 1，无法检查返回 2。扫描源码中的现行字面路径、已迁移输入、临时文件及同大小固件/大文件的 SHA-256；不是动态路径、设备可用性或恢复能力的证明。历史名称与重复件按迁移表中的精确路径及摘要识别。不要通过修改旧摘要掩盖新文件。新增合法协议例外需说明来源并补测试。

本机另可执行 `python -B pilot/local/tools/tests/test.py all`（含 WSL 构建，不含真机）与 `python -B pilot/tools/verify_local_snapshot.py`（私有快照、ZIP、符号导出和 SQLite）。[AP 查询](ap-symbols-fx30.md) · [CP 校验](cp-symbols-fx30.md)。

迁移前先查使用者、脚本、状态与备份依赖，记录原路径、大小、修改时间、摘要和目的地。活动项留原地，登记 `archive/migration/pending_migrations.json` 的 `pending` 数组（`original`、`reason`、负责人；明确批准才加 `approved: true`）。空闲并确认依赖后再迁移，绝不覆盖冲突文件。历史原始记录不改写；先查 `previous_*.tsv`，再按 `path_mapping.tsv` 的 `original` → `new` 追溯。清理前记录可重建来源；独立取证、部署与恢复副本不可仅凭哈希相同删除。结束时清理自身临时物、复查严格检查并汇报路径和未测项。
