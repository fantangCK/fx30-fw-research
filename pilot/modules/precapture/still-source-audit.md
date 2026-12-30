# FX30 6.01：被动快门事件源审计（2026-12-29）

**结论：现有 Pilot 接口中没有已验证的被动 S1/S2 订阅。保持未绑定。** 这里的订阅指原厂仍独占原消息，另行通知观察者机身半按、全按及各自释放；观察者不接管接收、不注入、不改内存、不与原厂竞争出队。结论限于本次可用接口，不断言固件内部不存在广播。

范围：ILME-FX30 6.01；仓库 `9760f5a` 加当前工作区（含未提交的 Canvas、SigmaUI、预拍代码），`pilot/upstream` 固定为 `827b900199ba74097aa2d82a7f40c52d79c9abd2`。仅核对本地源码、发布头文件、既有诊断记录和离线模块导出；没有连接相机。下列路径相对 `pilot/`。

## Canvas：有客户端声明，不等于有事件源

- [本地 shared.h](../pilot_canvas/shared.h) 的 `pilot_canvas_set_s2_interceptor()` 只是用 `dlsym` 查找 `pilot_canvas_set_s2_interceptor_v1`，找不到返回 `PILOT_STATUS_NOT_FOUND`。`PilotSharedCanvas` 和扩展表只提供图层操作。[input.h](../pilot_canvas/input.h) 处理调用方传入的触控手势和焦点；`drawing.inc` 的 `pilot_canvas_probe_v1` 检查显示端，`shared.inc` 的 `pilot_canvas_run_on_ui_v1` 调度调用方的任务，均不产生按键。
- [本地构建](../common/build.sh) 编译 `modules/pilot_canvas/pilot_canvas.c` 及其包含文件，可选合入 LCDCal，不编译上游 `canvas_shutter_input.c`。本地实现没有该 setter。离线交叉检查：`readelf -W --dyn-syms` 查看已有 `local/archive/modules/lcdcal/lcdcal_preview/run_001/pilot_canvas.so`（AArch64，SHA-256 `e29edb7447433e60d3035194cdd1d03f47d9336a38de7ca82ea2ee627cdd9e53`），有 `pilot_module_model_fx30`、`pilot_shared_canvas_v1`、`pilot_canvas_attach_v2`，无上述 setter 或快门观察导出。仅证明该预览样本，不代表机身加载版本。
- [上游实现](../../upstream/modules/pilot_canvas/canvas_shutter_input.c) 的 setter 只替换全局唯一的 `g_s2_cb` / `g_s2_user`，不检查接收端是否工作；返回 `OK` 不能证明有事件。回调只收到 S2 电平，返回非零可改写或丢弃消息；**即使始终返回零**，也会占用该槽，且事件依赖 `canvas_install_shutter_input()` 对定时接收路径的 `memory_patch`。`canvas_shutter_half_held()` 和 `canvas_shutter_last_s2_ms()` 是同一路径更新的内部状态，不是独立订阅，后者也不记录释放。[目标表](../../upstream/modules/pilot_canvas/canvas_target.c) 无 FX30，未知目标能力为零。

## 其他回调和诊断为何不够

| 候选 | 实际提供的内容 |
| --- | --- |
| [PilotApi](../../upstream/patch/pilot.h)、[SDK](../../upstream/sdk/README.md) | 没有物理键监听注册。`PilotCpMemCallback` 通知异步写入或补丁完成，`probe_uipc` 查询通信状态，日志是输出端。`pilot_pm_hook.h` 的监听对象是挂起和恢复。 |
| [PilotStillHub](../../upstream/sdk/pilot_general_hook.h) | `register_listener` 的事件只有 `MAIN/SCN/THM_PRE_ENC`，载荷是编码前图像，不报告触点或半按取消；建立该管线还涉及 CP 补丁。收到图像不能倒推按键时刻。 |
| [MenuUI](../menu_ui/pilot_ui_registry.h)、[SigmaUI](../sigma_ui/pilot_sigma_ui.c) | `register_observer` 观察语言和描述。`SigmaUiPageV2.on_event` 仅处理活动页导航、拨轮和触控；`pilot_fx30_sigma_event_v1` 接收外部传入的动作，非订阅。上游 `sigma_input_hook.c` 的 `S1_HALF` / `S2_FULL` 是键名，菜单退出逻辑依赖接收拦截，不是公开快门通知。 |
| [SDK 状态读取](../../upstream/sdk/pilot_appfw_state.h)、[本地 AP 检查](still_ap.h) | `pilot_appfw_is_s1_or_afon_held` 是用户 AF 与 AF-ON 的逻辑或，且 `pilot_target_select.h` 没有 FX30 分支。`Pre-Capture Status` 的 `PHOTO_AP` 只是按需快照。既有[单拍记录](still-input.md)中一次确认存片的窗口 76 次 S2 读数均为零，另一次 456 点也全零；采样有空档，不排除短脉冲。AF 不是 S1，S2 低时来源字段不是事件。 |
| [物理键缓存](still_input.h) | `fx_still_input_probe_v1` 需要外部快照读取器；[SDK 读取实现](../../upstream/patch/pilot_memory.c) 仅接受 `appFw.so` 可读加载段，不覆盖 `libObj`。双读一致不证明新鲜度或来源，也不提供边沿。 |
| [App32 回放](still_event.h) | [6.01 既有取证](still-input.md)显示原厂向同一输入队列发送，阻塞和定时接收共用成功路径，由原厂释放消息。没有发现向 Pilot 分发副本的接口。额外接收者会抢消息。`fx_shutter_observe()` 只解析调用方提供的转换前 32 字节副本；`from_type=1` 不证明机身来源。 |

[预拍 API](precapture.h) 的 `attach_v1`、`attach_levels_v1` 是**提供方接入**，`event_v1`、`sample_v1` 是数据入口，并不向相机注册。不能用上述候选补齐 `FX_PRE_SAFE` 或 `FX_PRE_SOURCE_OK`，也不能放宽 [photo_agrees()](pilot_precapture.c) 的否决条件。

## 重新评估的通过条件

1. **先证明接口和所有权。** 取得明确支持 FX30 6.01 的发布契约、匹配实现与实际导出，确认注册、撤销、回调线程、载荷寿命和丢失通知。追到独立广播或只读副本；注册失败、重复注册、并存和解绑均不得替换其他回调、改变原厂消息或影响原厂收发。仅有符号、返回成功或日志标签不通过。
2. **再证明边沿。** 先用不可变副本做 host fixture，覆盖初始已按下、半按取消、完整按放、快速连按、长按、重复、乱序、缺边、时间倒退、外部来源及解绑后迟到。后续另行授权的机身验证须有独立操作时间线，逐次比对 S1/S2 按下和释放，统计遗漏、重复和延迟；对照只触发 AF、触摸、遥控、间隔拍摄及原厂菜单和拍摄行为。不能用存片数量替代边沿对照。
3. **失联不推断松开。** 断流、模式切换、挂起恢复、WBI、冷启动或重新绑定后丢弃旧轨迹，重新确认双键松开。电平会话还需不超过 500 ms 的独立新鲜读数，不能定时重发旧边沿。未另证照片模式、待机、存储、互锁和全按前完整主图来源前，快门观察也不能授权预拍或保存。
