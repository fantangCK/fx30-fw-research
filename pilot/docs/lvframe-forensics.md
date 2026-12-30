# FX30 LV 帧路径取证（lvframe）

> 已退役，以下仅为历史证据。现行构建已移除该探针及其菜单回调，见 [OPD-only](monitor-precapture.md)。

目标：在不猜测 `/dev/stream2`、native presenter 或编码器缓冲区的前提下，找到 FX30
LiveView/LCD 真实帧描述符（格式、宽高、stride、有效区、缓冲区所有权），为
`pilot_monitor` 提供已验证的帧源。取证完成前只报告通知阶段，不显示任何合成画面。

## 2026-12-29 真机回读（FX30 6.01）

卡包 `38BB8E765C3A7F7A`：15/15 初始化成功，`observer=registered`，启动约 20 秒记录 `see kind=LCD seq=1`，384 条映射、44 条 wvt。用户三次查询均为通知阶段，并非连续像素证据。中文 OSD 缺字。菜单候选 `4b26476f…` 保留中文菜单，LiveView 提示使用英文，非 ASCII 输入回退 `Check Pilot menu`；Host 通过，已写卡，待冷启动验收。私有日志 `pilot/local/modules/precapture/lab/lcd_test/run_001/latest.log`。

## LCD 控件复核与按需采样（2026-12-29）

对照两次启动，290 个控件、44 类的首索引及数量一致。appFw.so RTTI：`+0x440d420` 为 scr0132_0001_presenter，`+0x41d1a60` 为 view，`+0x41d5340` 为 view_histogram（3 个，首索引 34）。model 是 view+16 的 24 字节条目表，首字指向 `fill`，旧日志的 model vtoff 并非虚表。新启动三个对象前 256 字节未见直接落在所记录两段 stream2 映射的 64 位指针；不能排除其他映射或间接引用。

卡一菜单 4b26476f、lvframe 2ad888da、monitor 28b44920，完整清单 855594e4，SDB 回读 19/19，远程重启后新包 `1638281C62D74563` 初始化 15/15。`LCD 画面源` 在未绑定时请求下一次 LCD 回调采样，重复请求合并。复核 presenter/view/model 和控件虚表，只比较原厂 0x1745300 访问范围 +440..491 内的 13 个字，记录 `LVFRAME hist` 的 seq、param_delta、baseline、changed 和 matched。不读取参数内部指针，不把变化掩码解释为亮度或 RGB。保持曝光固定，在原厂 DISP 直方图开启时分别遮挡、照亮，再关闭直方图复测；每次点完退出菜单，等待取景更新。回退用私有 `monitor-update-5qmgjqwq/before`（保留英文 OSD）或 `osd-update-ujnn5k17/before`（本轮前）。

### 第四阶段首次采样

本次启动日志中 `LCD Frame Source val=1` 后约 2 秒收到 `seq=98 matched=3/3`。控件 34、35、36 均为 `param_delta=440`（0x1b8），`baseline=1 changed=0000`。这是同一回调内三个控件的首样，不是三组明暗对照；不足以判断场景响应或像素可用性。私有证据 `pilot/local/modules/precapture/lab/hist_live/run_010/latest.log`。后续逐次确认日志有新增序号，再改变一个条件。

### 亮场与自动采样候选

亮场 `seq=1223` 控件 34 的 `changed=0800` 仅表示 +0x1e4 所在 4 字节改变，35/36 未变。暗场未见新增菜单动作或采样，不作对照。`SDB_PS_OFF` 是无线省电设置，不能作为 LCD 休眠证据。

`PILOT_LV_HIST_SERIES=1` 仅诊断构建开启；首次 LCD 回调起 65 秒内，间隔至少 5 秒、最多 12 组，不补采，无后台线程。核对 `param == widget + 440`，自动日志 `idx:变化掩码:+0x1e4低字节`，星号为新基线。无像素，不直接读取帧缓冲。候选 0a750095 已写卡 19/19，已远程重启验证；回退 `pilot/local/modules/precapture/lab/series-update-ox2ud1je/before`。

### 自动采样实测（FX30 6.01，包 6BC878975076D04E）

SDB 重启后约 26 秒重连，15/15 初始化成功。首次 LCD 回调在启动后 11 秒，16–72 秒共 12 组，序号 17→415，每组 3/3。三个控件 +0x1E4 低字节始终为 01/00/00，首组之后全部变化掩码为零。用户确认已按暗→亮→暗切换镜头盖，实际切换时点未独立记录。三个控件的 +0x1B8..+0x1EB 在采样点均未随明暗变化，停止用该范围判断亮度；不能推断原厂直方图本身不变。下一步区分 view_histogram_data 绘制对象与 ds_histogram_data_yrgb_t 统计来源，二者均不能直接当作 RGB 帧。私有日志 `pilot/local/modules/precapture/lab/series_boot/run_001/latest.log`。

## 链路

```
appFw presenter update (vtable slot, 每帧)
  -> pilot_lv_lcd_update_hook / pilot_lv_evf_update_hook   (menu_ui.so)
  -> pilot_lv_notify_frame_hook                            (获取已注册回调)
  -> pilot_lv_frame_hook_v1(presenter, flag, is_evf)       (lvframe.so, 只读)
  -> api->log->print "LVFRAME ..."                          (sd:/pilot/log.txt)
  -> SDB pull 离线分析 -> 未来 adapter -> pilot_monitor_submit_rgb24_v2
```

menu_ui 侧只发通知，绝不把 presenter 当像素缓冲、不写 native 对象。lvframe 侧同样
只读：所有 native 内存访问走 `api->memory_read`，不写、不提交帧、不碰 `/dev/stream2`。

## 实现要点

- **hook 注入**：`tools/build-device-menu.sh` 在 menu.so 变换阶段向
  `pilot_lv_text_widget.inc` 注入 notify 代码（SDK 源保持冻结，base.so 哈希
  `da953d82…` 校验不受影响）。仓库 `modules/menu_ui/pilot_lv_text_widget.inc`
  是参考副本。
- **2026-12-29 真机已验证观察者注册**：旧菜单只在首次更新 `dlsym` 一次。先收到 LCD 更新、后加载探针时，失败会被永久缓存。`test_lv_notify.c` 已用延迟 dlopen 复现，不能据此断定此前真机零调用只有这一个原因。新菜单由 `tools/menu_v3.py` 引入 `modules/menu_ui/lv_frame_notify.inc`。`lvframe` 初始化完成后向已加载的菜单调用 `pilot_lv_register_observer_v1`，原子发布一个常驻回调；重复注册同一回调允许，不覆盖其他观察者。仅适用于整组冷加载，不支持运行中卸载或替换。
- 日志先看 `LVFRAME observer=registered`；`legacy-menu` 表示旧菜单，`busy` 表示已有其他观察者。再看 `LVFRAME see kind=LCD`，并非旧文列出的 `dump`。收到通知不证明有像素。
- **模块顺序**：modules.json 中 `pilot_lvframe.so` 位于 `pilot_monitor.so` 之前
  （后者的 `pilot_monitor_frame_adapter_v1` weak 检查依赖此顺序）。
- **marker 不绑定**：lvframe 导出 `pilot_monitor_frame_adapter_v1` 只为打开监看
  菜单选项验证门，不调用 bind——只更新通知诊断，不启用叠加。
- **转储内容**（`LVFRAME` 前缀，全部经 api->log）：
  - `LVFRAME init appfw=0x…-0x… memread=1`：appFw.so 映射范围与 memory_read 可用性
  - `LVFRAME see kind=LCD|EVF pres=… seq=…`：presenter 变更时全量转储
  - presenter/view/model 前 0x100 字节 hex
  - view widget 表（count @ view+0x5DD0，基址 @ view+0xA05DF8，FX30 布局）
    的唯一 vtable 清单 `wvt idx=N vt=0x… n=K`（指纹类名待离线比对 appFw.so）
  - `LVFRAME map …`：最多 384 行 /proc/self/maps（帧缓冲多为匿名 rw-p，不能只记 .so）
  - `LVFRAME beat kind=… seq=…`：每 4096 次调用心跳一次，证明 hook 存活
- **节流**：每种输出最多两次完整快照，trylock 忙时跳过，之后仅心跳；UI 线程上只读，不写。

## 历史部署（旧 dlsym 版）（2026-12-29）

- 设备 SD `pilot/`：15 模块合并包，`pilot_lvframe.so`(11) `pilot_monitor.so`(12)
  `pilot_precapture.so`(13) `pilot_usb_storage.so`(14) `pilot_usbssd.so`(15)，
  lvframe 在 monitor 之前。
- 卡上 hash 已核对：`pilot_lvframe.so=09c45115…`，`pilot_menu_ui.so=5a9214ab…`
  （dlsym 版），`pilot_monitor.so=bb35cd48…`（v2）。发布目录
  `local/lvframe-release/`，部署脚本 `deploy.py`（备份→推送→读回→失败回滚）。
- 已重启加载：`modules.json count=15`，全部 status=0，LVFRAME init 正常。
- **待验证**：相机进入 LiveView 后 `LVFRAME see/beat/map` 首次出现。

## 判读方法（拿到日志后）

1. `wvt` vtable 地址落在 appFw.so 范围内 → 用 `qemu/firmware/rootfs/usr/lib/appFw.so`
   离线定位类（RTTI/vtable 引用、updateFrame/drawFramebuffer 符号附近）。
2. maps 中匿名 rw-p 大块（≈屏幕尺寸×2~4 字节）→ 候选帧缓冲；与 presenter/view
   对象字段中的指针做范围匹配，锁定描述符。
3. 确认格式（RGB565/RGB888/YUV）、stride、有效区、写入方后，才实现 adapter：
   复制到自有 scratch → `pilot_monitor_submit_rgb24_v2(frame,out,cap,og)` →
   LCD 合成面另行验证（不能原地写 presenter）。

## 坑位备忘

- glibc≥2.38 在 `_GNU_SOURCE` 下把 sscanf/strtoull 重定向到 `__isoc23_*`，
  相机 libc 2.25 没有——lvframe 的 maps 解析用手工 hex 解析，禁用 *scanf/strto*。
- SDB `sd:` 路径走 Sony `Fsys_*` API，PUT 不建目录；`modules/<name>/config.json`
  缺失时 menu_ui 回退默认标题，可安全跳过。
- `modules/build-sync.sh` 中 `PILOT_MONITOR_LAB=1` 需要 `PILOT_LVFRAME_LAB=1`。只设置旧的 `PILOT_MONITOR_FRAME_ADAPTER` 不会提供帧源。USB Storage 旧编译故障不适用于本轮已交叉编译的候选。
