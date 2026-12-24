# FX30 仓库维护与构建入口

本仓库只保留可复现的源码、当前相机测试包和诊断测试；历史构建包、临时 evidence、backup 不作为发布输入。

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

- `RAMFX_DIAGNOSTICS=1`：启用诊断菜单/日志。
- `RAMFX_ADC14_LAB=1`：ADC14 参数实验（必须同时设置 diagnostics）。
- `RAMFX_SENSOR_TRACE=1`：传感器选择追踪；与 ADC14 lab 组合时使用 `RAMFX_ADC_TRACE_PAIR=1`。
- `RAMFX_PARAMS_V5=1`、`RAMFX_PARAMS_V6=1`、`RAMFX_SELECT_V7=1`、`RAMFX_WATCH_V8=1`：按依赖链逐级启用 ADC selector 诊断。
- `RAMFX_RELEASE=1`、`RAMFX_PB_EXACT=1`、`RAMFX_CL_DIAG=1`：相机测试/播放诊断组合。

## 当前保留产物

- `ramfx/release/fx30-6.01-ramfx-formal/`：当前 ADC14 相机测试包。
- `ramfx/test/adc14-v94/`：已真机验证的回归测试包。
- `ramfx/tests/`：ADC14、selector、shadow、trace 的离线测试。

历史包和临时取证已删除；需要重建时使用上述唯一入口，不要再复制生成带随机后缀的版本目录。

## 目录约定

- `ramfx/modules/menu/`：唯一正式菜单入口。
- `ramfx/modules/features/`：共享声明；功能源码按 `adc14/`、`raw/`、`capture/`、`camera/`、`creative-look/` 分组。
- `ramfx/release/fx30-6.01-ramfx-formal/`：当前正式相机测试包。
- `ramfx/docs/playback.md`：合并后的 R8/PB/OG 播放记录。
- `r7-candidate` 与 `package-20261221-5.7k-cl` 是旧候选和旧打包快照，已移除；正式源码以 `modules/` 和统一构建脚本为准。

