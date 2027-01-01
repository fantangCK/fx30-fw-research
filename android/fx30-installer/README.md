# FX30 Installer for Android — RAMFX / Pilot

## 2.0.0（versionCode 26）· Pilot 增强核心候选版

内置 FX30 6.01 增强核心 `ff5a57f5…45716a35`，基于 [Himpq/Pilot 及贡献者](https://github.com/Himpq/Pilot)，非上游发行版。DOWN 和挂载事件监听、启动诊断快照已编译，尚待真机验证。`9319cfd8…`、`ca5e38bc…` 可从“更新 Pilot 框架”升级或直接进入分阶段卸载；无需先更新再卸载。当前版本不重复写入。本次仅提供 APK 和校验文件；SD 模块包仍在测试，暂不提供。

“核验并清理 AP 临时文件”支持单独的 DSO 成功回执或完整的五文件更新残留。更新残留必须具有匹配的完整镜像、已知常驻核心、无旧路径 DSO 和明确只读的 `/usr`。五文件还需逐字节匹配 FX30 writer 两份、更新模式、与已安装核心相同的暂存 DSO 及成功回执。手机端备份并校验，清理前复查占用及内容，完成后重新检测。未知状态、额外文件或不完整集合不清理，不更改桌面活动计划。此路径与卸载后清理独立。

## 两条安装线（必须分开）

应用现在明确分为两个部分：

- **RAMFX**：Android 通过 USB-OTG + Sony Service Mode 进行**临时 RAM 加载**。它只写服务分区临时分块和触发库，不写 firmware/PDT；关机并拔电池后卸载。使用应用的 `RAMFX · 临时加载` 页面。
- **Pilot**：**持久化 AP/CP 固件注入**，现在由 APK 直接执行。APK 内置 FX30 6.01 AP/CP writer、patch plan 和 Pilot DSO，并在 Android USB Service Mode 上执行只读预检、写入、读回和结果校验。使用应用的 `Pilot · 固件注入` 页面。桌面 `fx30.py` / `pilot_flash.py` 仍作为对照、恢复和离线工具。

两条线禁止叠加安装或混用 payload。发现已有 Pilot、RAMFX 残留或未知修改时，必须停止，不得强制覆盖。

Build with `gradlew.bat --offline assembleDebug testDebugUnitTest` and Android SDK 34.
The `formalAssets` task imports the Windows release from `../../ramfx/release/fx30-6.01-ramfx-formal`
into generated assets. The legacy `src/main/assets` directory is not packaged.

## Legacy local diagnostics APK (not a release)

FX30 Installer 2.0.0 (versionCode 26) now packages the RAMFX 1.0.9 formal assets; HS50 4:2:2 is
already in that formal payload. The `-PramfxLab108` path is only a legacy diagnostics route for
Still Fan and other non-formal instrumentation. To rebuild that diagnostics payload on WSL ext4:

```bash
RAMFX_OG4_HS422_LAB=1 bash ramfx/build-package.sh --diagnostics "$CAMERA_ROOT" "$OUT/payload"
```

Copy that entire `payload` directory to `dist/fx30-ramfx-1.0.8/payload` in the
repository. From `android/fx30-installer`, run:

```bat
gradlew.bat --offline -PramfxLab108=true :app:testDebugUnitTest :app:assembleDebug
```

This selects versionCode 15 and separate pinned legacy test digests. The APK keeps the
existing application ID and uses the local debug signing key. Do not load over
Pilot or another active RAMFX session. It is not needed for HS50 4:2:2; check
[Still Fan](../../ramfx/docs/still-fan.md) for the remaining diagnostics limits and recovery.

## RAMFX 安装方法（chunked，RAM-only）

1. Offline check of the manifest, every `ramfx-NN.part`, the reassembled `ramfx-menu.so`, the
   trigger and the trigger's embedded module SHA-256. This step does not use USB.
2. USB-OTG: MSC `054C:0E0E / 054C:0E76` -> Sony Service Mode `054C:0336`, PMCA-RE authentication.
3. Read-only known-answer check: the camera's `DeviceInfo.xml` must be the ILME-FX30 6.01 file.
4. Nothing is written if a foreign leftover, `/tmp/jbusy` or a previous RAMFX result is present.
5. Each part is written and read back byte-for-byte; the trigger is written last.
6. Parts and trigger are deleted in the same session, then the camera's trigger/module results
   are read. The load only counts as done with `install TRIGGER_OK` and `install PUBLISHED`.

## RAMFX 卸载 / 恢复与清理

- **Unload / restore** deletes only parts and trigger whose contents still match this release.
  RAMFX itself lives in camera RAM; power the camera OFF to unload the menu. No firmware, PDT or
  setting is modified.
- **Clean scratch** removes matching parts, the trigger, the legacy `stage.so`/`rampatch.result`
  and recognised RAMFX result files (size and SHA-256 are logged first). Foreign files are kept.

## Offline self-test

Tap **离线自检 / Offline self-test** without a camera. It reports missing, reordered, resized or
corrupted parts, wrong model/firmware, checksum mismatches and non-AArch64 ELF headers. This is an
integrity check only: it does not execute the module and cannot prove camera compatibility.

## Boundaries

- 61440-byte part chunk limit (Windows splitter) and 65520-byte single upload bound are separate limits.
- USB bulk transfers are chunked by the transport, not by the file layout.
- Passing offline checks and USB transfer is still not a capture test on the camera.

## GitHub update check

**获取更新 / Check updates** uses the GitHub REST API against `fantangCK/fx30-fw-research`.
Once per cold start it checks the newest stable APK among 30 releases in the background, dynamically discovers `.apk` assets instead of
requiring one exact file name, asks the user to choose when several APKs are present, downloads the
selected asset with OkHttp, requires a matching SHA-256 digest or checksum entry, then hands the verified
APK to the Android system installer through `FileProvider`.

Release publishing therefore must include one installable `.apk` asset and a SHA-256 checksum asset.
`SHA256SUMS.txt` remains the preferred name, but the checker also recognises renamed files containing
`sha256`/`checksum` and single-hash `.sha256` files. If several APK variants exist, their purposes must
be clear from the asset names because the app cannot infer variants automatically.

## Pilot 一键检测

在 Pilot 首页点击「一键检测 AP + CP」，可先点后接线。单项检测也会等待 Sony MSC（054C:0E0E / 054C:0E76）最多 90 秒，等待期间可取消。检测要求从 MSC 开始，不复用恢复后的旧 Service 连接；检测到多台候选设备会停止。进入服务模式后按提示授予 USB 权限。

一次连接读回 AP、CP 和常驻 DSO。正常时运行两项临时检查并显示 WBI；若发现残留文件则只核验镜像及 DSO，显示「需复核」并列出路径，不清理残留、不运行检查程序、不自动写入固件。相机忙时停止。检测结果不是写入授权，不替代冷启动验收。

## Pilot 安装方法（Android 测试版，未真机验收）

1. 保持供电，连接 FX30 6.01（MSC）。Pilot 离线核验会检查六个资源的 SHA-256；不是桌面完整 doctor。AP、CP 检查会临时上传检查程序，不改固件。
2. 先检查 AP。首次安装要求原厂完整镜像且无常驻 DSO；每次操作重新预检。安装后核对完整 AP 和 DSO。成功后断开 USB、关机拔电池至少 10 秒，冷启动后再次执行 AP 检查。
3. CP 可选。检查 CP，按提示先清理 WBI；安装要求 AP 和 DSO 为当前目标。CP 使用 project-uipc-rebuild（9171fdfe…），历史版本不作为损坏修复。成功后冷启动再查 CP。
4. 每次写入前保存对应镜像前像、已有 DSO 和有效设备 WBI 备份；结果、校验记录位于应用私有 `no_backup/pilot/<毫秒时间>/`，卸载应用会删除。异常时保持供电、保留现场，不盲重试。完整恢复需分别处理 CP、AP；AP 完全卸载不会还原 CP。

Android 仅支持内置 DSO 和已登记旧版升级，WBI 恢复仅使用机内备份。不含 SDB 模块更新、编译、自动冷启动验收或自动修复。桌面恢复请使用仓库 wrapper。离线验证不代表真机拍摄或断电恢复验收。

## Pilot 模块部署（手机 OTG 读卡器）

**Build 26：Pilot → GitHub 下载模块包**。从 `fantangCK/fx30-fw-research` 最近 30 条发布中筛选正式版附件（如 `FX30-Pilot-Modules-6.01-v2.0.0.zip`，最大 16 MiB）。可与 APK 同一 Release 或独立发布。按 GitHub SHA-256 digest、同名 `.zip.sha256` 或 `SHA256SUMS.txt` 中的对应文件名校验。校验及包内检查通过后，点击「对比更新」选择 SD 卡，预览后再点「备份并应用」。下载不自动写卡，临时 ZIP 校验后清理。没有在线包时仍可导入本地 ZIP。

**2.0.0 Build 24：Pilot → 模组管理 · 启用与更新**。关机取卡，用 OTG 读卡器选择含 DCIM 的 SD 卡根目录。选择「管理卡上模块」无需 ZIP；开关仅控制下次启动，保留文件、配置与偏好。Menu UI 必须排第一，最多 64 个文件、32 个启用项，单模块 2 MiB、启动合计 8 MiB。卡目录不超过 16 MiB、512 项、8 层。仅启用可信且兼容的模块，模块依赖需自行确认。

「导入 ZIP → 对比更新」接受完整包或增量包。空卡需要包含 Menu UI。ZIP 根目录为 `pilot/`，含 `modules.json`、`modules.meta.json`（device=FX30-6.01，format 1 或 2）、`SHA256SUMS` 和 AArch64 `pilot_*.so`，可选对应 `modules/pilot_*/config.json`、`layout.json` 和 README.txt。每个清单条目都应包含相应二进制；未列入清单的文件可单独启用。不按固定发行名单过滤 SDB、Fn、预拍摄、Flash、PPLUT 等。包内摘要只校验一致性，不证明来源；比对发布方提供的 ZIP 摘要。APK 不内置模块，module-assets 仅供测试。导入状态只保留在页面实例中。

安装/更新和启动开关独立；版本比较使用逐文件 SHA-256 及 `history` 中由旧到新、末项为本版的摘要数组。未知版本默认跳过，可手选替换，已知降级禁止。配置默认合并：`defaults` 和 `defaultText` 保存默认摘要和原文，有基线时更新未修改字段，无基线时保留现值并补新键；菜单布局追加新增 ID。也可保留原文件或显式恢复包内 JSON。不会重置 `.pref`。写入前核对预览；暂存、校验、保留 `fx30_backup_*`，完成后安全弹出再装回相机。遇到失败保留暂存和备份，不要盲目重试。

基于 [Himpq/Pilot 及贡献者](https://github.com/Himpq/Pilot)，许可见下文。

先写 `/fx30_stage_<时间>/` 并读回。旧 `/pilot/` 改名为 `/fx30_backup_<时间>/` 后才切换新目录，最后再完整读回。目录切换不是掉电原子事务，失败时尝试恢复。若中断，请勿使用该卡启动；在电脑上备份所有目录，检查后将原备份恢复为 `/pilot/`。成功后在 Android 安全弹出卡，装回关机的相机，开机验证菜单。需要真机验证手机挂载、目录改名和相机模块加载。

## Pilot attribution

The embedded AP/CP writers, Pilot DSO and FX30 patch plans are derived from [Himpq/Pilot](../../pilot) and the related FireHydrant research. They remain subject to the Pilot GPL-3.0-only licensing and notices in `pilot/LICENSE` and `pilot/NOTICE.md`.


### APK 已接入的 Pilot 直接操作

- `ap-update-pilot`：只更新 `/usr/lib/pilot_fx30.so`，不重写 AP hook 窗口
- `ap-restore`：还原 AP 窗口并处理 WBI2
- `ap-purge`：删除 Pilot DSO 与设备端备份
- `ap-legacy-purge`：删除旧路径残留 `/usr/lib/pilot.so`（仅认已知哈希 `9785c8de…`，用上游默认路径 writer 执行 purge，不改 appFw 窗口）
- `ap-full-uninstall`：卸载向导的 AP 还原阶段，不再同会话执行 `ap-purge`。仅在还原和读回成功后，按提示冷启动、重新连接并复核 AP/CP、DSO、WBI、挂载和残留，单独确认清理。手机不能自动证明相机已经冷启动。历史 `do_not_reboot` 不适用此流程，保持供电，不重试。
- `cp-restore`：恢复 CP stock 镜像
- `cp-repair-restore`：`force-restore` 修复 CP mixed/corrupt 状态
- `wbi-clear`：备份并清除 WBI2
- `wbi-restore`：恢复设备端 WBI2 备份

`p-update-pilot` 按桌面工具命名应为 `ap-update-pilot`，APK 按正确命令接入。

### 恢复后的临时文件

一键检测遇到 `pilotflash.result` 时会另存并展示可识别的上次结果。`/tmp/jiritsu` 位于服务 flash 分区，断电冷启动不会自动清空这些文件。若出现 `do_not_reboot`，请保持供电并停止写入；完成断电冷启动后，仅当 AP、CP 完整镜像均为原厂且 DSO 不存在时，使用「安装与恢复 → 核验并清理 AP 临时文件」处理完整的五件套。该操作核对 writer、计划、模式、结果并保存手机备份，删除前重新比对，先删除触发器及执行输入，结果文件最后删除；随后立即运行一次只读 writer `check` 复核 AP baseline、WBI zero 和 `/usr` 只读。`reason=remount_ro` 的 purge 失败回执仅在 AP/CP 原厂、DSO 与机内 WBI 备份均不存在、五件套逐字节匹配且手机原始卸载记录及 SHA-256 核验通过时才允许手动清理，其余失败、未知或不完整一律保留现场。完成后重新一键检测，不要用 `ap-purge` 清临时文件。

### 2.0.0 恢复诊断

2.0.0 起，AP/CP writer 在读取到结果后、解释成功或失败前，先解除 `libJit.so`、staged writer、mode、plan 等执行输入；即使 writer 返回失败，也不会再把已武装的服务触发器留在相机上。结果及 writer 生成的备份/恢复证据仍保留。旧版本留下的完整五件套仍按原有受控流程处理。

请覆盖安装，避免卸载或清除应用数据导致手机端操作记录丢失。在 Pilot 中执行「一键检测」，区分以下证据：

- AP/CP 原厂仅表示所读镜像哈希匹配，不代表卸载成功。`remount_ro` 是上次操作的失败记录，不代表当前挂载状态。
- `/usr`：发现占用文件时跳过 writer，只尝试读取挂载信息。无法读取或信息矛盾显示 `unknown`；占用时拿不到可信 mountinfo 属预期；精确 purge `remount_ro` 现场先经本地备份后解除暂存武装，再由只读 writer 实测 `/usr`。其他历史失败仍保留现场。
- AP 首次安装：预检及正式写入暂存前各读取一次 `pilot_fx30.so` 与 `pilot.so`，仅两者均明确不存在时继续。空文件、未知文件或读取错误均阻止安装，不自动删除。不依赖此前的一键检测结果。
- `/usr` 写入门禁：所有 AP 写入操作执行前要求 writer 实测 `/usr` 为只读；若执行前已可写，writer 会保留可写状态且 `remount_ro=0` 为空成功，故此类回执（含 `usr_was_rw`）一律不被接受。purge 完成后 APK 再运行一次独立 writer check 复核只读，未确认只读则报错并提示保持供电。`/usr` 非只读时拒绝写入，确认其余状态干净后冷启动可恢复只读再试。
- `Legacy DSO`：一键检测单独报告 `/usr/lib/pilot.so`（旧版路径）。当前版本 DSO 不存在不代表该路径无残留；已识别残留可用「安装与恢复 → 清理旧版 pilot.so 残留」处理，未知文件拒绝删除。
- `WBI backup`：仅检查机内备份文件是否存在及基本格式，不代表实际 WBI 头已清除。暖启动快照显示「未确认」表示本次未获得实时状态（如占用时跳过 writer），与「不存在」含义不同。
- `Local purge receipt`：仅最近一次产生了 purge 结果的 purge 族操作（`ap-purge`/`ap-full-uninstall`/`ap-legacy-purge`）可作证；更早的匹配记录、未到达 writer 的运行和检测副本均不算。DeviceInfo 仅为机型级，匹配不证明来自同一机身，也不授权删除。

出现 `do_not_reboot` 时保持供电，保留日志，不重试写入。清理仅限上述受控路径。若 AP/CP 完整镜像均为原厂、当前及旧版 DSO 与机内 WBI 备份均不存在、本地原始 purge 回执精确匹配 `reason=remount_ro/mode=purge`，且仅剩 `/usr` 挂载未确认或可写，APK 会明确提示“卸载主体已完成”：此时不要反复一键检测。残留的 `libJit.so` 是服务模式加载入口，仍携带 purge 指令时再次进入服务会话可能重复执行；先用电源键正常关机，等待后取电池至少 10 秒冷启动，再连接相机执行「核验并清理 AP 临时文件」。该步骤会先解除暂存武装，再用只读 writer 确认 `/usr` 已恢复只读。不要在开机状态直接拔电池。其他失败、未知或不完整状态仍保持供电、勿重启。诊断摘要保存在本次应用私有目录的 `AP.diagnostic.txt` 和 `CP.diagnostic.txt`。

### 2.0.0 安装向导

- Pilot 页顶部「一键安装 Pilot」先检查安装包和当前 AP/CP。每次写入都需单独确认；读回成功后点「下一步」，按提示手动冷启动并在同一相机上重新检测。CP 可跳过。已安装且核验通过的组件不会重复安装。SD 卡部署改用手机 OTG 读卡器，需选择卡根目录并核对卷标。向导中断后重新进入会从检测开始，不会续写。
- RAMFX 页「一键安装 RAMFX（临时）」确认后核验分包，最长等待 MSC 90 秒。授权后显示五步进度；仅完整的触发和模块结果、驻留与 puremem 核验通过才显示临时加载成功。请在相机上检查菜单，加载不等于拍摄验收。
- 等待连接时可取消，写入过程中不要拔线。核验异常时保留供电并复制日志，不会自动重试、清理历史恢复记录或自动重启。

### Build 26 source and test inputs

The AP/CP writers and plans are unchanged from Build 19. To inspect or rebuild the enhanced Pilot DSO, initialize the pinned Pilot submodule in a clean checkout, then from the repository root run `git -C pilot apply ../android/fx30-installer/third-party/Pilot/fx30_boot.patch`. See `pilot/tools/build-fx30-framework.sh` for the FX30 toolchain and sysroot requirements. Based on Himpq/Pilot and contributors under GPL-3.0-only with the Section 7 Module ABI Exception; see `third-party/Pilot/LICENSE` and `NOTICE.md`.

`ModulePackTest` uses the private `module-assets/fx30-modules.zip` fixture when available and is skipped otherwise. No test ZIP is packaged in the APK. The APK SHA-256 is `a63a34cfc3755efd9b86088ad59da4ca61214a99c5fd0f4ff66e067c81edc65b`.
