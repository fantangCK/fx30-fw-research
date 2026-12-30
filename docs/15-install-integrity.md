# FX30 6.01｜Pilot 与 RAMFX 安装完整性

2026-12-29，主仓 `9caf0f9` 加工作区修改。以下结论来自主机测试、历史备份和已保存的读回，不是当前相机状态。未连接相机、未刷机、未执行 QEMU 或新 DSO 真机验收。

| 入口 | 功能 | 恢复边界 |
|---|---|---|
| `fx30.py` → 6 → 3 → 1 | Pilot 首次完整安装，AP 和常驻 DSO 复核后再进入 CP | 持久修改。AP 和 CP 分别还原；卸载 AP 不会还原 CP。 |
| 6 → 3 → 2 | Pilot 单项检查、维护和恢复 | 只走 `pilot/pilot_flash.py`；保留 `pilot/local/device/flash/` 计划、`device/state/` 备份及 `logs/flash/` 日志。 |
| 6 → 2 | Pilot SD 模块管理 | SD 卡操作不是框架安装。 |
| 8 → 1 / 2 / 3 | RAMFX 离线校验 / 真机导入 / 清理同包残留 | 临时写入服务文件，读回后清理，不固化 Pilot 或 AP/CP 固件。清残留不卸载运行中的菜单，原厂设置可能持久化。 |

## Pilot 三项均以同一 fx30-targets 源码锁为准

来源为 `pilot`（fantangCK/Pilot `fx30-targets`，基于 Himpq/Pilot `a8a3a76`，主仓 Gitlink 锁定具体版本）。使用 `targets/fx30/patch.json` 的 AP 与 CP 表，`models.json` 提供 FX30 runtime。**原厂 AP/CP 镜像来自相机，不是从 GitHub 下载的整镜像。**

- AP：上游 `patch/build_pilot_ap_flash.sh` 和原始 C 源码。通用预编译 writer 指向 `/usr/lib/pilot.so`，不能直接用；本仓仅在编译时传入上游 FX30 的 `/usr/lib/pilot_fx30.so` 及对应临时路径。`ap-prepare` 显式传入经校验的 writer。
- CP：使用该提交自带的 `patch/pilot_cp_flash.so`，哈希与 `patch/cp_flash.py` 一致。
- DSO：默认构建为 FX30 轮询版，GCC 13.3、55,536 字节、AArch64、GLIBC_2.17。增强版的两个实验钩子不在安装白名单。`bash pilot/tools/build-fx30-framework.sh --verify-only` 只核对构建，不覆盖已暂存的 DSO、writer 或设备计划。
- `pilot_flash.py` 核对 `patch`、`sdk`、`models.json`、`targets/fx30` 和 `tools` 的 Git 树摘要及工作区，另校验 AP/CP writer、DSO 和 map。原有计划中的旧 DSO 只作为历史证据；升级前必须走原有 wrapper 和 WBI 流程。

```sh
python pilot/pilot_flash.py plan
python pilot/pilot_flash.py dso-build
python pilot/pilot_flash.py map-check
python pilot/pilot_flash.py dso-check
python pilot/pilot_flash.py doctor
```

`dso-build` 在 Windows 调用 WSL Ubuntu。其他 sysroot 可在 WSL 中用 `PILOT_SYSROOT=/path/to/fx30-root bash pilot/tools/build-fx30-framework.sh`。默认只读 `/root/fx30/fx30-qemu/runtime/analysis/menu-root/lib/` 的相机库。新产物为 `pilot/local/device/flash/pilot_ap_flash.so` 和 `pilot/local/build/current/pilot_core/pilot_fx30.so`。`dso-use-local PATH` 只接受同一哈希。升级上游或更换编译器时须重新审查构建差异，不要仅替换哈希放行。

| 构件 / 读回 | SHA-256 |
|---|---|
| AP 原厂 | `72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883` |
| AP 目标 | `7bc8582f98c06554c2e8a84e59a60c61f4bd6501b03c099bc4355d34b02f6ce5` |
| CP 原厂，mask 0x0 | `2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247` |
| CP 目标，mask 0x3 | `fc4cda0ea998e3f8a11563198415e8a20884edebf12ad052b408be8d2ea48226` |
| FX30 AP writer | `7c388eb2eb26e6f5d810d5fa252492e5eec0e242d8600ddc4798deafeb169530` |
| CP writer | `10147e91eab2c25e59b849e8fd425ead53c94a33d7c269f2a1aa7f1aafbb6f9a` |
| FX30 默认轮询版 DSO | `9319cfd889c10ceb5b00b26af54ea60ef2c9dbbcfce898f7231f39625ec3e0de` |

### 判定与恢复

- 完整向导对必要步骤传 `--expect baseline` 或 `--expect patched`，不以退出码或人工确认代替读回。首次 AP 要求原厂完整前像、四窗口正确、无残留 DSO；写后清 WBI2，按提示关机拔电池至少 5 秒再复核 AP 与常驻 DSO。旧计划不能用于新装。旧版 DSO 更新前需单独 `ap-prepare` 核对已安装的完整 AP 目标，确认只适用于当时的活动计划，30 分钟内有效，尝试更新或还原即失效；从已验证的原厂前像另建上游计划，仅更新成功后切换活动计划，不改旧计划的载荷。
- CP 仅在需要相应功能时写入。完整安装前检查原厂全镜像、大小、窗口和无残留，重新上电后独立执行 writer 检查。30 分钟有效期是**本仓额外限制**；检查失败、写入尝试或时间异常时不可复用旧证据。不能凭时间戳证明同一机身或实际断电，操作者仍需确认。成功后按提示拔 USB、关机、拔电池至少 10 秒，无卡冷启动复核。异常中途不得盲目断电、重写或清 WBI；保留日志并按上游恢复提示处理。
- 历史日志：2026-12-27 13:57 UTC AP 读回为 patched + 旧 DSO；14:04 UTC CP 为 baseline；14:08 UTC CP 检查 USB 不可用。以上不同会话不能合并为当前机身结论。旧 DSO 与历史计划只作对照及恢复依据。

## RAMFX 独立验收

菜单、默认 CLI 和导出都使用 `ramfx/release/fx30-6.01-ramfx-formal/`，不再隐式使用 `prebuilt/`。显式指定自建包只检查该包自洽性，不代表正式发布身份。正式包模块和 trigger 另核对固定哈希；模块 150,360 字节，三片 61,440 / 61,440 / 27,480。验收同时要求 trigger 的机型、完成标记、整包 SHA-256、大小、分片数、模块结果，以及菜单的完整 `PUBLISHED`、驻留和 puremem 状态。异常时保留 `captures/`，不要重复导入；必要时用原包清理，按提示冷启动并复核设置。电源键待机和 WBI 暖启动不等于拔电池冷启动。

```sh
python fx30.py load-ramfx-chunked --dry-run
python -m unittest discover -s tools -p "test_*.py"
```

本轮离线复核：上游 `prepare_ap.prepare` 使用本机原厂备份在临时目录生成新计划，前后像命中表中两项；上游 `classify_cp_image` 识别两份 baseline 和一份 patched 备份；RAMFX 模拟传输后服务残留为零，并复核历史正式包结果。未改机身备份、活动计划或 SD 卡。构建和离线测试不证明上机可启动、模块兼容、录制或成像成功。
