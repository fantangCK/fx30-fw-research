# Pilot FX30 6.01｜OG4 阶段验收记录（2026-12-28）

**工程候选，不放行真机。** Git 69def6e07955ba8079f11dd3d3729359f3fbe91b 加现有工作区。相对路径基准 `pilot/local/og4-audit-20261228-081102/`。全部操作限 Pilot 和离线参考；未上卡、未刷机、未连接设备。默认包只恢复本轮排列开关，不是旧 SD 备份、原厂固件恢复或异常状态修复程序。

## 0–1 基线与证据

工作区基线 source.tar、source.sha256、baseline.diff、sdk.diff。见 og4-delta.md；final-delta/{inputs.json,pal.csv,ntsc.csv} 与修改前的两份 CSV 一致。未覆盖任何生成表。只读取证无需设备恢复。

## 2 事务安全

- 原实现用首行 4/16 字节短写模拟，返回 -43 后首行不等于 stock（旧版失败断言）。现在两个构建均经 patch_avcam、og_layers 实际调用链，先预检 CP、记录、输出、编码器、libmpr、选配 LCD，再写入并整体验证；4K 退出先检查再拆播放。已尝试的写入逆序核对、只恢复自有前像；只有明确报告的短写可按前缀恢复。真实 mmap memcpy 不报告短写，不明残值拒绝覆盖并锁止。记录行按最新未管理字段合并。失败层日志与人工恢复提示，未增加 watchdog。
- Host：`bash pilot/modules/tests/run.sh STOCK_APPFW` 通过，含两个排列、模式互斥、原生画质、并发忙、5.7K guard、HD OS、导航和 stock 录制表重建。新增 test_og4_av.c 包括跨构建拒绝、混合/未知、读失败、记录写入后报错、libmpr 双向短写、逐层恢复、播放退出失败锁止与重复 Reset。独立 og4_order、og50、og50_mode 通过，后者不进入包。见 final-host.log、run.log。
- 限制：冻结构建 SDK 自带导航 fixture 在原基线即断言失败（test_navigation.c:243），完整 host 回归使用项目 upstream 匹配的菜单与 fixture；打包另跑冻结 SDK 的 menu-v3/i18n 测试。menu-root 的 appFw 非原厂哈希，被生成器拒绝；核验改用同一分析目录 ui-originals/appFw.so（72d9136f…）。未跳过原厂校验。
- 未覆盖真实并发硬件写、总线异常、所有 hook/播放半提交、AP 与 CP 跨电源周期一致性。记录及 libmpr 是与 5.7K 共用的事务代码，5.7K 仅有 host 回归，不保证真机无回归。锁止只在当前进程有效。故障时停止录制测试，保留日志和各层读回，不盲重试、不换包覆盖混合状态，人工确认恢复方案。

## A 构建验收

Ubuntu WSL `/tmp/og4.q7TdDM`，df 确认为 ext4；aarch64-linux-gnu-gcc 13.3.0；SDK `/root/pilot-check-1226`，库 `/root/fx30/fx30-qemu/runtime/analysis/menu-root`。两次独立 opengate/build.sh 与 modules/build-sync.sh 包内模块逐字节相同。每包 10 模块，解压验证 SHA256SUMS、manifest 集合、菜单优先、AArch64、GLIBC ≤2.17、pilot_module_init 与 FX30 marker。除清单外只有 pilot_opengate.so 不同。构建日志 0.log、1.log，逐模块 verification.log。OG57=1、RAW_NATIVE_ONLY=2（ADC14 只读监测）、OG50/HS_PROFILE/PROXY/QEMU 实验均关。与机主已有卡配置未比对。

|verified/ 下文件|SHA-256|
|---|---|
|FX30-601-Pilot-OG4-default-recovery.zip|5dae121fa3e914e791b5a77c746e1e4af6a8643194ff2a02d54f3b88bc2c05a0|
|FX30-601-Pilot-OG4-order-lab.zip|6d20b83c2a13993b86cebc06d02d28c857734c88cc392dbfa927d60cc28c07dc|

## 放行状态与恢复

A 仅离线通过。QEMU 未启动，真机录制、回放、实际 Reset、休眠/WBI/冷启动全部未测。实验影响所有 4K OG，而非只改 PAL。未经另行授权不操作相机。获准后先只读核对机身、固件、已有修改、配置、镜头及恢复条件；按 handoff 第 5 节 stock→默认→单变量，以 HS PAL 50p 420 为首项。正常换包前在原构建 Reset 并确认各层 stock；故障锁止不按正常换包流程处理。若涉及固件写入严格遵守 AGENTS 的 WBI 和 wrapper 规则。

B–D 等待带来源的逐步表及消费者证据；E 未做跨电源自动恢复。F 未开放，需 A/B、依赖项和单独授权后再测 HS PAL 50p 422 100/200M；现有重启原因尚未定位。无实拍成片结论。
