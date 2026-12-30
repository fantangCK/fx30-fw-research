# pilot/local 实验目录归档（2026-12-27/28）

> 历史记录。现行入口见[工作区说明](local-workspace.md)。旧路径按私有迁移表追溯，历史备份可能已不在本机，未经复核不可用于部署或恢复。


`pilot/local/` 是 gitignore 的本地工作区。2026-12-28 清理时，以下实验目录在
写入本文档后被删除。本文档保留每个实验的目的、关键产物哈希、验证状态与
重建方法；`.so`/`.zip`/`.bin`/`.log` 等二进制产物本身不再保留，需要时按
「重建方法」一节重新构建。真机验证状态以 `p0-validation.md` 各条记录为准，
本文档只做索引与补充。

## 保留未删的目录

- `current/`、`sync/`、`build/`：现役候选包与构建管线（README 约定）。
- `evidence/`、`tools/`：QEMU 截图与本机脚本（tools 内脚本仍引用
  `pilot/local/build|current|flash|evidence`）。
- `flash/`、`flash-logs/`、`device-state/`、`sd-backups/`：刷机计划、日志、
  设备恢复资料与卡备份，README 明确勿清理。
- `menu10/`、`menu10-layout/`、`menu10-settings/`、`menu10-i18n/`：菜单
  i18n 功能线仍在迭代（2026-12-28 晚），不属于「旧测试内容」。
- `README.md`、`adc14-log.py`：后者被 `tools/fx30-sdb.ps1` 引用，且会
  重建 `adc14-logs/`。

## videomodel/variants/ —— pilot_videomodel.so 变体工作区（9 个）

每个目录是同一构建管线的冻结快照：`build.sh` 在 WSL ext4 里
`mktemp -d /tmp/videomodel.XXX`，复制 `pilot/{modules,tools}`，带实验环境
变量跑 `modules/build-sync.sh`，host 测试通过后把 `.so` 拷回；
`package.py` 再从 `build.path` 指向的临时目录组 `default.zip`/`unified.zip`
并逐项 SHA 校验。`build.path` 指向的 /tmp 目录随 WSL 重启失效，重建须重跑
`build.sh`。

共同基线变量（所有变体相同）：`PILOT_SDK=/root/pilot-check-1226`、
`PILOT_A6700_SYSROOT=/root/fx30/fx30-qemu/runtime/analysis/menu-root`、
`PILOT_RAW_NATIVE_ONLY=2`、`PILOT_OG57_LAB=1`、`PILOT_OG_UNIFIED=1`。
第二遍「default」构建会把各 LAB 变量清零。

| 目录 | 额外变量（=1） | pilot_videomodel.so SHA256 前缀 | 备注 |
|---|---|---|---|
| release | 无 | 37eed175386f37c2 | 基线发布构建（09:25） |
| lcd57 | PILOT_OG57_LCD_LAB | 94e274ab18d87c57 | LCD 5.7" 守卫变体；产物 `unified-lcd57.zip`；已部署 card1（见 card1-* 条目） |
| keep | PILOT_OG57_LCD_LAB | 75c18b90c95cfe12 | 4K OG 显式 Standard/规格保留（p0-validation 201 行）；与 lcd57 变量相同，差异在当时源码树 |
| resume | +PILOT_OG_INTENT_LAB | b58dd5dcfc2036cf | 偏好重读/阶段 3（p0-validation 209 行） |
| hs200 | +PILOT_OG_HS200_LAB、INTENT | f40822e32a8f2246 | HS200 画质档（p0-validation 215 行，未部署） |
| hs100 | +PILOT_OG_HS100_LAB、HS200、INTENT | 60e4bfc3c17833f6 | HS100 画质档（p0-validation 221 行，未部署） |
| toast | +HS200、INTENT | c5e40c82caaa886b | toast 提示变体（13:24） |
| stephooks | +HS200、INTENT | b9260c98721117d1 | step hooks 变体；另有 card1 部署验证日志（deploy/pull/verify-*.log、SHA256SUMS.card1*）；同 hash 已上 sdb-57k |
| 422-rebuild | +HS100、HS200、INTENT | 08cb4b102544c56c | 4:2:2 重建（最新 .so 20:15；zips 14:16）；含 host-57k-handoff.log、card1-stage.bin |

注意：变量组合不能唯一标识变体——keep/lcd57、hs200/stephooks/toast、
hs100/422-rebuild 的 export 行相同，实际差异来自构建时工作区源码状态。
重建只能近似复现，精确 .so 以本文档哈希为准（多数已在 p0-validation.md
记录完整 SHA256）。

`videomodel/` 顶层另有零散产物：`card-videomodel.so`（card1 在卡模块）、
`pilot_videomodel-5.7k-lcd.so`、`pilot_videomodel-readback.so`（读回候选）、
`hs200-frame*.png`（HS200 取景截图×3）、`vm-module.log`、`card1-ls.txt`。

## OG / 视频管线实验

- `og-v3/`：多变体包矩阵 `default/hs50/movie57/order/proxy` 各一份 zip +
  `before-card/` 卡上前像。
- `og-v4/`：`unified.zip` + `pilot_menu_ui.so`(0f148007) +
  `pilot_opengate.so`(77126d21) + 两个 card 构建目录。
- `og-color-0606/`：CL 色彩实验，含样片 `C0604.jpg`/`contact.jpg` 与
  looks/videomodel module 日志。
- `og-readback-v2/`、`og-readback-zapzaqg5/`：同一 `pilot_opengate.so`
  (b70ceaf452808d38) 的回读验证与 zapzaqg5 运行日志（cp.json/log.txt/
  module.log/summary.txt）。b70ceaf4 也是 og4-g 部署的 opengate。
- `og4-audit-20261228-081102/`：OG4 审计工作区，含
  `01-audit.patch`/`02-transaction.patch`/`03-acceptance.patch`、
  `baseline.diff`、`delta/`、`verify.py`、host/final 日志——审计方法与
  补丁草稿的完整现场。
- `og4-g-20261228-082956/`：`entry-release` 构建 + `pilot_opengate.so`
  (b70ceaf4) + `pilot_checks.so`(a92b84a5) + modules.json/log.txt。
- `og422-proof/`：4:2:2 证据帧 `606-610.png/.pts`、`612.json`、
  `compare.jpg`、`og609-612.jpg` 对比图。
- `og57-hs/`：`PILOT_OG57_HS_LAB=1`+HS100+HS200+INTENT 全变量实验包
  （build.sh/package.py 同 videomodel 管线）；产物 pilot_videomodel.so
  c9e76553、menu_ui d4b2ed34、checks b779d2d9；含 card1-20261228-210124
  部署目录与 host.log。
- `video-native-test/`：`pilot_opengate.so`(ed0c09b7) 原生视频菜单测试件。
- `video-picker-test/`：`pilot_menu_ui.so`(c76f13cd)+`pilot_opengate.so`
  (7b829407)+`pilot_playback.so`(1d5be522) 选择器测试组合。
- `og-logs/`：三次 OG 运行日志目录（20261227-235235、003519-pb、005508-clpb）。

## ADC14 / RAW / 连拍实验

- `adc14-logs/`：设备 `sd:/pilot/log.txt` 拉取存档。含
  `probe-crash-20261227-210751/`（CP UIPC Probe 触发相机重启的取证：
  log.txt、fuse.log、pilot_raw-module.log、cpmem-readbacks.txt、
  pull-console.txt、SHA256SUMS；对应 p0-validation.md 114 行记录）、
  `remote-current/`（当时的 config/module 日志快照）、`raw-live.log`。
  `adc14-log.py` 仍会向此目录写新日志。
- `adc14-status-fix/`：`pilot_checks.so`(ff4ad5f2)+`pilot_menu_ui.so`
  (7724a4cf) 状态修正实验件。
- `raw-write-sync/`：`pilot_raw.so`(d160c1e0) ADC14 写同步候选。
- `burst-adc14-monitor/`：`pilot_raw.so`(592e4c4e) 连拍+ADC14 监控件。
- `uipc-transport-validation/`：`pilot_checks.so`(af4d7297)——与
  p0-validation 部署记录中的 checks 哈希一致。

## 风扇 / 温控 / 诊断探针

- `fan/`：fan 模块实验全套。探针源码 `fan-observe.c`/`fan-pulse.c`/
  `fan-ui-check.c`（include `pilot/modules/fan/pilot_fan.c`，经
  `dl_iterate_phdr` 找 libfan.so 基址，BO 偏移 71=policy、2=mode、
  61=heat，采样 0x16330 区）；`fan_upm_probe.so` 由 `pilot/tools/
  fan_upm_probe.c` 编译；部署件 `pilot_fan.so`、`fan-config.json`；
  `deploy-fan-v2/v3.ps1`、`update-fan-only.ps1`、`run-fan-get.ps1` 为
  SDB 部署脚本（流程：token→pull 基线→hash 校验→push→读回→runso；
  v3 期望远端 hash 9D05CF2A…）；`fan-observe.ps1`/`fan-ui-check.ps1`/
  `test-fan.sh` 为编译+运行封装。探针源码全文见附录 A。
- `thermal/`：温控/UPM 取证约 70 个文件。内容：UPM/thermal 变量内存
  dump（`thermal-now*.bin`、`thermal-sdb-*.bin`、`entry0/entry3-*.bin`、
  `upmroot-*.bin`）、反汇编文本（`imthermal-disasm.txt`、
  `thermal-*-disasm.txt`、`upm-*.txt`）、CP 扫描输出
  `thermal-cp-scan.{bin,log,valid}`（范围 0x011B0000–0x01200000、
  step 512、0 errors/43s）、`heat-menu.c/.ps1/.so` 与
  `heat_upm_probe.so`/`run-heat.ps1`/`test-heat.sh`（checks 模块温度
  菜单探针）、`temp-verify.py`（cp_read_sdb 读 0x11f9830 热变量）。
  结论类小文件：`thermal-report.txt`（guest 无 /sys/class/thermal、
  hwmon，只有 power_supply）、`thermal-watch.txt`（多时刻寄存器快照，
  数值稳定）。
- `cp-scan/`：CP RAM 只读扫描工具与产物。`scan_cp_readonly.py`（CPMEM
  READ 0x011B0000–0x01200000）、`cpread_bin.py`（任意 VA 区间 dump）、
  `scan_cp_refs.py`/`xref_cp.py`（对
  `device-state/cp-backups/before-cp-baseline-*/cpapp-b.bin` 的 ARM
  MOVW/MOVT 与字面量交叉引用分析，该 bin 在 device-state 保留）、
  `cp-live-*.bin`、`cp-ref-scan.txt`。
- `checks/`：`pilot_checks.so` 构建产物（可由 `pilot/modules/checks/
  build.sh` 重建）。
- `diag/`：`fsys-diag.c/.so` 一次性诊断探针（Fsys_Open 试 C–H 盘
  /pilot/README.txt + /dev/mmc* 节点枚举；源码见附录 A）。
- `logs/`：`device-log-current.txt`（441K 设备日志拉取）。
- `lv-temp-20261228-192152/`：`pilot_checks.so`(c08677a4)+
  `pilot_menu_ui.so`(55956287) Live View 温度实验件。

## Tone / CL 实验

- `tone/`：Creative Look tone 实验。`pilot_looks.so`(63810975)、
  `look-engine-data.h`（引擎数据头文件）、子目录
  `check-20261228-193102/`、`check-20261228-203753/`、
  `labels-20261228-211141/`（各含寄存器/资源 .bin 与 comparison.txt）、
  `recovery/`。对应 AGENTS.md 中未移植的 LOOK_TONE 项。

## SDB / 卡部署快照

- `sdb-deploy/`、`sdb-verify/`：同一组 `pilot_checks.so`(b779d2d9)+
  `pilot_fan.so`(f421ee26) 的部署与校验快照（含 config.json、
  modules/、SHA256SUMS）。
- `sdb-57k-20261228-191610/`：5.7K 部署快照，`pilot_videomodel.so`
  = stephooks hash（b9260c98）+ `og.pref` + log/module 日志。
- `card1-20261228/`、`card1-deploy-check/`：card1 上
  `pilot_videomodel.so`(94e274ab = lcd57 变体) 的部署与读回校验
  （含 card1-ls.txt 同源信息）。
- `card1-after-stephooks/`：stephooks 部署后 card1 的 module.log/
  pilot-log.txt 读回。

## 其他

- `modules-layout/`：菜单模块布局 before/after 校验（check.sh 以
  PILOT_RAW_NATIVE_ONLY=3 重建 raw3.so 对比 before.hash；originals/、
  verified/ 存档）。
- `analysis/`：反汇编与卡上件分析输出（atomic/card/cmd387/rowmap .dis、
  `pilot_raw-card-388b.so`、`card-current-20261227/`），可由二进制重生成。
- `hotspot-1015257126/`：`loglink.cfg`+`server.pem`，12-26 热点/
  loglink 实验残留。
- `archive/`：`20261226-before-adc/`（build/device/packages 旧包）、
  `20261226-before-row-cl/`（`FX30-601-RAW-A000-test.zip` + pilot/）。

## 附录 A：关键探针源码（删除前留档）

```c
// fan/fan-observe.c —— libfan.so 状态采样 + 可选 pulse 请求
#include "../../modules/fan/pilot_fan.c"   // 原为 ../modules/（相对 local/）
#include <time.h>
#include <link.h>
static int findfan(struct dl_phdr_info *i,size_t n,void *p){(void)n;if(i->dlpi_name && strstr(i->dlpi_name,"/libfan.so")){*(uintptr_t *)p=i->dlpi_addr;return 1;}return 0;}
static void sample(char *out,size_t n,uintptr_t base){
 volatile unsigned *v=(volatile unsigned *)(base+0x16330);
 size_t z=strlen(out); if(z<n) snprintf(out+z,n-z," [%u,%u;%u,%u;h=%u]",v[0],v[1],v[59],v[60],v[54]&255);
}
int sdb_probe_main(const void *api,const char *args,char *out,size_t n){
 (void)api;uintptr_t b=0;dl_iterate_phdr(findfan,&b);
 if(!b || *(uint32_t *)(b+0x1e08)!=0x5280d222 || !fan_upm_matches() || !fan_bind_osal(&fan_bus))return -1;
 dl_iterate_phdr(find_fan_controller,NULL); if(!fan_state)return -7; int pol=fan_bo_get(&fan_bus,71);
 snprintf(out,n,"mode=%d policy=%d",fan_bo_get(&fan_bus,2),pol);sample(out,n,b);
 if(!args||strcmp(args,"pulse"))return 0;
 const char *e=fan_request(&fan_bus,1);if(e)return -2;
 for(int i=0;i<6;i++){nanosleep(&(struct timespec){1,0},NULL);sample(out,n,b);}
 e=fan_request(&fan_bus,0);if(e)return -3;
 nanosleep(&(struct timespec){1,0},NULL);sample(out,n,b);
 size_t z=strlen(out);snprintf(out+z,n-z," end mode=%d policy=%d",fan_bo_get(&fan_bus,2),fan_bo_get(&fan_bus,71));return 0;
}
```

`fan-pulse.c`：同骨架，`args=="pulse5"` 时 policy==0 前提下
`fan_request(1)`→睡 5s→`fan_request(0)`，回报 BO mode/policy/heat。

`fan-ui-check.c`：在 observe 基础上加 UI 通路验证——要求 mode==2 且
`fan_confirmed(0)`，`pilot_apply_choice(fan_page,0/1)` 切菜单项并对比
`fan_page[0].value` 读回。

`heat-menu.c`：include `pilot/modules/checks/pilot_checks.c`，调
`temperature()` 读 options[2]/[8]/[9] 输出 `Max=/Next=/Peak=`。

`fsys-diag.c`：`dlsym(RTLD_DEFAULT,"Fsys_Open"/"Fsys_Close")`，枚举
C:–H: 盘 `/pilot/README.txt` 与 `/dev/mmcb*`、`/dev/mmca-char` 打开结果。

Python 侧工具（cp-scan/、thermal/temp-verify.py）均为 SDB/CPMEM READ
只读扫描器：`cpread_bin.py` 按 argv 区间分块 dump；`scan_cp_readonly.py`
固定 0x011B0000–0x01200000/512B 步进写 .bin+.valid+.log；
`scan_cp_refs.py`/`xref_cp.py` 在 cpapp-b.bin 上找 0x01000000–0x02000000
字面量与 ARM MOVW/MOVT 交叉引用；`temp-verify.py` 每 2s 读
0x11f9830 指向的热变量组。

## 附录 B：部署脚本模式（fan/*.ps1 等）

所有 run-*.ps1 / deploy-*.ps1 同一骨架：
`$env:SDB_TOKEN` 从 `%LOCALAPPDATA%\FX30Pilot\sdb-10.243.206.2.dpapi`
（DPAPI SecureString）恢复 → WSL 内
`aarch64-linux-gnu-gcc -O2 -fPIC -shared -nostdlib` 编译探针到
`local/<topic>/` → `python pilot/upstream/tools/sdb.py 10.243.206.2
-p 5555 runso <so> [args]`。deploy 脚本额外做 pull 基线→SHA256 比对→
push→pull 读回→hash 一致才算成功，部署前把远端旧版存
`<topic>/backups/fan-backup-<时间戳>/`。
