# FX30 6.01 — Still Fan（实验）

`/usr/kmod/upm.ko` GNU build ID `606e9de0ba59fbb94636859680d4b0a7fad7fddf`，本地镜像 SHA-256 `c17c863e08ca40dd5de52b9aa517edd252dc76715e62ec559eb03dd21dee697b`。真机核对了 build ID，非全文件散列。`AVBB_SCN_START_VIDEO.so` 的 DWARF 提供 BO 枚举。

- `.text+0x1ce18`：`GET_BATTERY_OPTION` (0x920172)，每个请求各取一个 BO 字节，回复队列按值释放。`pilot/tools/fan_upm_probe.c` 只查 mode、heat、rec、policy。
- `+0x23eb8` 监听 BO 2/61/70/71，`+0x23f28` 投递给 UPM_TSK_FAN (0x80920915)，消息为小端 0x80000001 加 mode、policy、rec、heat 各一字节。`+0x24118` 消费；`+0x24200` 另处理热警告。仅允许 Still=2、rec=0、heat=0 和已知策略，提交前再次检查模式。不写 BO、PDT、CP 或内核内存。仅在模块初始化时核对 appFw 原厂表并恢复第四行 Always Off 可见性，不调用策略 setter。
- `.rodata+0x11f8` 的三元组：非 Movie 四档均 `(6,0,0)`；Movie 待机 OFF 仍为 `(6,0,0)`，Minimum 为 `(8,3,1)`。旧版 Minimum 真机反馈未启转。新版 On 只在单条风扇事件中使用 mode=1、policy=3（Movie 待机 Off in Rec，对应 `(6,2,0)`），Off 使用真实 Still 和原策略。命令缓存不是转速反馈。

2026-12-28：host `test_fan.c` 通过；真机 GET 观察 Movie→Still，策略均为 0。旧版 SDB 通过一次性探针调用同一 `fan_request`，On → 5 秒 → Off 均入队，结束 mode=2、policy=0、heat=0。未验证实际风量、连拍、菜单冷加载、模式切换竞态及休眠恢复。GET 非原子；原厂事件可覆盖请求，菜单值可能滞后。不常驻、不跨启动重放。初次探针的动态队列释放调用失败，已改成按值释放；如有遗留临时队列，完整断电重启后再测。

回退：先在 Still 待机选择 Off，使用部署前备份恢复 SD 的 `pilot_fan.so` 与 `modules/pilot_fan/config.json`，正常关机后冷启动。无需重刷 AP。

## 第二版：控制器读回

`libfan.so` 接收 0x82380691。`+0x185c` 将命令 6 转成内部命令 4；`+0x3854` 更新 selector；`+0x2cb8` 普通状态下 selector=2 选择目标 7，selector=0 选择 0。`+0x4364` 记录下游发送成功后的等级。菜单最多等约 200 ms，核对 selector、目标和已发送等级，不是转速反馈。未确认时显示 Fan output unconfirmed，不再仅凭入队更新开关。真机 Movie Auto 已观察到 1 和 7；不能据此外推 Still 转动。测试前正常关机并冷启动，核对原厂第四行，再在 Still 下测 On、Off 与实际风量。

## Still 真机控制器验收（2026-12-28）

SDB 临时探针在 Still、原厂 Auto 下分别走请求函数及 `pilot_apply_choice` 菜单回调，均观察到 (sent,target,selector) 从 (0,0,0) 到 (7,7,2)，每秒一次连续六次，再回 (0,0,0)。菜单值 1→0，前后 BO mode=2、policy=1。用户在复测时确认风扇实际转动（Still、原厂 Auto）。等级 7 不是 RPM；原厂 Always Off 下的物理起转和连拍仍待确认。新版只在核对控制器后更新回显；选择结果记录到模块日志。没有后台重放。
