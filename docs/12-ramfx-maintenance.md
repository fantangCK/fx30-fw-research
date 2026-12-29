# FX30 RAMFX 维护与构建入口

[RAMFX 文档导航](../ramfx/README.md) · [实测索引](13-tested-content-index.md) · [纯内存移植计划与进度](16-ramfx-puremem-port-plan.md)

正式构建以仓库源码和指定的相机库为输入。历史构建包、临时证据和备份不作为发布输入。

## 唯一构建入口

在 WSL 原生 ext4 中执行，不要在 `/mnt/e` 直接编译：

```bash
# 相机模块（默认生产构建）
bash ramfx/build-camera.sh CAMERA_LIB_ROOT OUTPUT_DIR

# 相机模块 + 分片触发器打包
bash ramfx/build-package.sh CAMERA_LIB_ROOT OUTPUT_DIR
bash ramfx/build-package.sh --diagnostics CAMERA_LIB_ROOT OUTPUT_DIR
```

`build-camera.sh` 负责模块和诊断参数；`build-chunk-trigger.sh` 是被 `build-package.sh` 调用的底层分片 helper，不单独作为版本入口。

## 诊断参数

- `RAMFX_DIAGNOSTICS=1`：启用诊断菜单及 [Still Fan 实验入口](../ramfx/docs/still-fan.md)，不自动请求风扇。
- `RAMFX_ADC14_LAB=1`：ADC14 参数实验（必须同时设置 diagnostics）。
- `RAMFX_SENSOR_TRACE=1`：传感器选择追踪；与 ADC14 lab 组合时使用 `RAMFX_ADC_TRACE_PAIR=1`。
- `RAMFX_PARAMS_V5=1`、`RAMFX_PARAMS_V6=1`、`RAMFX_SELECT_V7=1`、`RAMFX_WATCH_V8=1`：按依赖链逐级启用 ADC selector 诊断。
- `RAMFX_RELEASE=1`、`RAMFX_PB_EXACT=1`、`RAMFX_CL_DIAG=1`：相机测试/播放诊断组合。

## RAMFX watchdog 开发准则

新 RAMFX 项目或新功能在设计阶段必须同步评估重启/恢复模型，不能等功能完成后再补 watchdog。先回答状态保存在哪里、什么情况下会丢、丢失后是否有可信目标状态，再决定是否允许后台恢复。

### 1. 先按状态位置分类

- **AP 原生设置 / PDT**：通常不需要 watchdog；优先让原生设置、PDT 或用户显式操作恢复。
- **AP RAM patch**：进程或暖启动可能丢失，需确认加载链和幂等性。
- **av-cam RAM patch**：电源键 suspend/resume 后可能丢失，可考虑 watchdog，例如 HS200M。
- **CP RAM 状态**：电源键 suspend/resume 后可能回 stock，可考虑 watchdog，例如 ADC14 selector 和 Creative Look pack。
- **模块 static 变量**：只能代表 AP 内存仍保留的场景；若要覆盖 WBI 暖启动或更宽的恢复路径，必须另有原生设置、PDT 或持久化来源。

### 2. 允许做 watchdog 的必要条件

- 目标状态明确，并且重启后仍有可信来源。
- 写入前必须 live probe，不能仅凭模块 static 状态重放事务。
- exact match 时只读不写；只有缺失或确定属于已知 stock/target 状态时才写。
- 写入必须幂等，重复执行不产生额外副作用。
- mixed、foreign、未知或不完整状态必须拒绝覆盖，并保留人工 Reset/recovery 路径。
- 事务必须定义 clean failure、rollback 和 incomplete transaction 语义；incomplete/unknown 不得被后续 watchdog 盲目覆盖。
- 共享 CP DMA、`/dev/mem` 或 encoder/profile 资源时必须序列化；菜单操作、OG 激活和 watchdog 不能并发写同一资源。
- 必须有 cadence、失败退避和 boot-time/suspend-resume jump 检测；steady-state 不应刷日志或反复写硬件。

### 3. 不适合盲目 watchdog 的功能

OG、HD OS、playback 这类多阶段 pipeline/mode-sensitive 事务，不得由后台线程不看管线时机直接重放。此类功能优先使用显式 Reset/reapply、live adoption，或只做只读 inconsistency detector 并提示用户手动恢复。

### 4. 最小验证要求

- host fixture 覆盖 exact stock/target、暖重启回 stock、重复执行幂等、foreign/mixed 拒绝、读失败、clean failure 和 incomplete transaction。
- host cadence 测试覆盖首次 tick、周期、失败退避和 suspend/resume jump。
- 若功能跨线程，检查 mutex/serial session；若复用 CP DMA，必须走统一锁。
- release notes 必须标明 watchdog 覆盖的是电源键 suspend/resume、WBI 暖启动、进程重启还是冷启动；不能把拔电池冷启动宣传成可恢复场景。
- QEMU 只能验证菜单、内存路径和调度逻辑；真实 CP/av-cam 行为必须真机验收。

## 源码、测试与交付目录

| 用途 | 路径与约定 |
|---|---|
| 正式菜单 | [menu/](../ramfx/modules/menu/)：布局、动作、渲染分别看 `menu-layout.h`、`menu-actions.c`、`menu-render.c`。实际编译列表以 [build-camera.sh](../ramfx/build-camera.sh) 为准。 |
| 功能源码 | [模块分区](../ramfx/modules/README.md)；共享声明是 [features.h](../ramfx/modules/features.h)，不是 `features/` 目录。 |
| 离线回归 | [tests/](../ramfx/tests/) 存放测试源码；`ramfx/test/` 是本地测试包目录，两者不可混用。 |
| 正式交付 | [正式包](../ramfx/release/fx30-6.01-ramfx-formal/) 与[发布说明](../ramfx/release/fx30-6.01-ramfx-formal/RELEASE.md)。新构建使用独立空目录，不覆盖正式包。 |
| 历史材料 | [播放记录](../ramfx/docs/playback.md) 与[实验历史](../ramfx/docs/ramfx-history.md)。`r7-candidate` 与 `package-20261221-5.7k-cl` 已移除，不再复制版本目录作为源码分支。 |
