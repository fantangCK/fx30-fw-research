# FX30 Installer for Android — RAMFX / Pilot

## 两条安装线（必须分开）

应用现在明确分为两个部分：

- **RAMFX**：Android 通过 USB-OTG + Sony Service Mode 进行**临时 RAM 加载**。它只写服务分区临时分块和触发库，不写 firmware/PDT；关机并拔电池后卸载。使用应用的 `RAMFX · 临时加载` 页面。
- **Pilot**：**持久化 AP/CP 固件注入**，现在由 APK 直接执行。APK 内置 FX30 6.01 AP/CP writer、patch plan 和 Pilot DSO，并在 Android USB Service Mode 上执行只读预检、写入、读回和结果校验。使用应用的 `Pilot · 固件注入` 页面。桌面 `fx30.py` / `pilot_flash.py` 仍作为对照、恢复和离线工具。

两条线禁止叠加安装或混用 payload。发现已有 Pilot、RAMFX 残留或未知修改时，必须停止，不得强制覆盖。

Build with `gradlew.bat --offline assembleDebug testDebugUnitTest` and Android SDK 34.
The `formalAssets` task imports the Windows release from `../../ramfx/release/fx30-6.01-ramfx-formal`
into generated assets. The legacy `src/main/assets` directory is not packaged.

## Legacy local diagnostics APK (not a release)

FX30 Installer 2.0.0 (versionCode 19) now packages the RAMFX 1.0.9 formal assets; HS50 4:2:2 is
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

**获取更新 / Check updates** uses the hub4j GitHub SDK against `fantangCK/fx30-fw-research`.
It reads the latest GitHub Release through the SDK, dynamically discovers `.apk` assets instead of
requiring one exact file name, asks the user to choose when several APKs are present, downloads the
selected asset with OkHttp, requires a matching SHA-256 checksum asset/entry, then hands the verified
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

固件操作完成、无恢复警告后，关闭相机并取卡。用 OTG 读卡器把 SD 卡接入手机，不需要相机 USB 连接。Android 挂载后点 **Pilot → SD 卡部署 · 读卡器**，选择含 DCIM 的卡根目录，核对卷 ID，确认后自动解压并核验。读卡器不能验证相机型号、固件或 Pilot 安装状态，须人工确认。若系统禁止授权根目录、只读或未挂载，不会写卡，可导出 ZIP。不要格式化卡。

`module-assets/fx30-modules.zip` 是 Pilot `local/build/current/sd_update/run_003/pilot/SHA256SUMS` 对应的 FX30 测试包，另附同目录的 `pilot_sdb.so`（[Pilot](https://github.com/Himpq/Pilot)，Himpq 和贡献者），重新生成校验清单。不含预拍摄模块，14 个默认加载模块，SDB 仅随包复制，不自动加载，不含凭据或固件。来源与许可同下方 Pilot 说明。APK 核对归档和逐文件摘要。更新仅支持同机型、同加载顺序、相同 SO 文件集合的卡（允许缺少可选 SDB，拒绝覆盖不同版本的 SDB），保留现有配置及其他文件。原目录最多 16 MiB、512 项、8 层子目录；不符合要求改用电脑迁移。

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
