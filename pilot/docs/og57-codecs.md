# FX30 6.01 · 5.7K Open Gate 编码实验

适用 `pilot_videomodel.so` 统一实验构建。索尼原生「文件格式」「记录设置」仍显示原厂 4K 档名；进入 5.7K 后在这两处切换。Pilot 的 Encoder Status 和两次稳定读回后的提示显示的是**编码表目标**，不是文件实测速率。

| 制式 / 帧率 | 格式 | 索尼原档 → 目标 Mbps | 采样 |
|---|---|---|---|
| NTSC 23.98p | HS | 100 → 约 320；50 → 50 | 420 10-bit |
| NTSC 23.98p | S | 100 → 约 320 | 422 10-bit |
| PAL 25p | S | 140 → 约 320 | 422 10-bit |
| NTSC 23.98p / PAL 25p | S | 100 → 约 320；60 → 60 | 420 8-bit |
| NTSC 23.98p / PAL 25p | S-I | 240 / 250（保留原生 All-Intra 档） | 422 10-bit |

不提供 HS PAL、HS 422、HS 30M、DCI、真 24.00p、30/50/60p、代理录制、S&Q 和 5.7K 机内回放。NTSC 原为 HS 100M 422 时改用 100M 420，HS 50M 422 或 30M 改用 50M 420。PAL 原为 HS 时进入 S 25p。退出时恢复进入前活动档，不承诺恢复非活动格式各自的历史偏好。

## 依据和限制

- 本地 Pilot upstream `827b900`（本地 `origin/main` 的 `68398b7` 未改视频）：`modules/video_modes/video_mode_menu.h` 的 OG57K 行与 `movie_format_in_mode`；`al6k_tables.h` 的 `AL6K_57K_AVCAM` / `AL6K_57K_LIBMPR`，码控变更 `4d35c1a`。这是 α6700 的实现证据，不代表每一档有实拍验证。6K HS 的 150/200M 复用不用于 5.7K。
- FX30 使用 `ogfile57r300m1_fx30_v4` 的 HS/S 布局，11 组高码率参数换用上游三元组；`og_xavcsi_fx30_601` 定位原生 113、114、116、117 四个描述符，分别核对双核参数、profile key、码率类别、帧率与原始字节。S-I 只更新 24/25 的尺寸、分核、等级与 libmpr comb 9，不套用 4K 的 VPRF 指令。VPRF、XML、导入兼容性及实际成片均待验证。
- `gen_og57.py` 在原厂 sysroot 重新生成表。`PILOT_OG_UNIFIED=1 PILOT_OG57_LAB=1 PILOT_OG57_HS_LAB=1 PILOT_OG57_LCD_LAB=1 PILOT_OG_HS100_LAB=1 PILOT_OG_HS200_LAB=1 PILOT_OG_INTENT_LAB=1`；构建入口 `pilot/modules/videomodel/build.sh`。保留 4K 实验配置，不更新其它模块。
- Host：默认与统一版、NTSC/PAL 编码/灰行、跨编码预置和失败回滚、全管线模拟进入/还原、S-I 写入失败、保护及原厂 bank 一致性。AArch64、GLIBC 2.17。未验证 FX30 真机录制。

## 试机与恢复

1. 先停录，普通 Movie，Proxy Off，原制式下以旧版显式选择 Standard。确认成功恢复原生档位和 3840×2160，备份卡上原模块。若提示恢复待处理、出现错误或仍处于 OG，停止换版。
2. 仅替换卡上 `pilot/pilot_videomodel.so`，读回核对 SHA-256。不要热卸载；完全关机、等待写卡结束后重新冷启动。日志应有 `OG57 HS/S/S-I 320M test rc=1`。
3. 选 5.7K，先拍 S 低档对照，再分档短录；只在停录时切换。检查 `5.7K Sony settings confirmed` 与电脑端 MP4 的 5760×3840、帧率、编码、像素格式、平均码率、逐帧解码及偏色。不要用机内回放验证。异常立即停止。
4. 退回 Standard 并确认恢复，再用备份换回原模块、核对哈希并冷启动。若提示 Still recovery，先按提示在 Still 恢复管线，再回普通 Movie 选 Standard 完成原生档恢复。

## 独立 HS422 LAB（非上游默认，未真机验收）

在上述统一构建基础上加 `PILOT_OG57_HS422_LAB=1`。仅 NTSC 23.98p、普通 Movie、Proxy Off。原来 HS q17/q24 仍可用，另放行 q23（原生 50M 422 10-bit，保留码率）和 q16（原生 100M 422 10-bit，目标约 320M）。q27 仍禁用。区别于 4K PAL HS50 的 q8/q16，不开 PAL 或 50p。保留 HS 422 原始选择，S 与 HS 共用的 q16 按 fmt 区分显示。此版本的 HS422 行不再执行上文的 420 转换。

FX30 6.01 的 5.7K 表已有 HEVC comb 7、描述符 406/537、profile 101702/101705 和 0x477/486/474/47a 排列。未复制 4K 画幅、帧率或编码表。实验版 SHA-256 `4aadcb9971dfee645bf387bd6eb1cddd732dcbd7c26724cf7ee3a9b3d2697c26`。默认、统一、422 三组 host 测试及 AArch64/GLIBC 2.17 构建通过。

旧 FX30 Patch Kit 曾报告 HS 422 录制起始重启。先用空闲测试卡和 420 对照，再短录 50M 422，确认正常后再试 100M 422。必须用电脑确认 HEVC、5760×3840、24000/1001、yuv422p10le、无明显偏色和解码错误；机内提示不是成功证据。遇重启、异常或偏色停止，不反复触发，不使用机内回放。
