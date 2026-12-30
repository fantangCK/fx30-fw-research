# α6700 照片预拍：FX30 复用边界（2026-12-29）

**先查 FX30 是否有可达的原厂 Timeshift 启动与选帧链，不是先找半按 JPEG 或补一个 RAW 引用接口。** α6700 是 AP 提前配置、CP 原厂快门路径启动、CP 延迟完成并分流；不是 AP 监听 S1 后模拟 S2，也不是全按时把曝光 ID 列表重新交给相机。本地 [控制器说明](README.md)与 [still_owner.inc](still_owner.inc) 的 `HOLD/DROP/SUBMIT` 是自定契约，不是上游已提供的接口。FX30 6.01 已追到的普通路径只有 S1 准备、S2 获准后启动（`still-cp-static.md:26–30`）；这既不证明有预拍，也不能排除另有受控分支。保持未接入。

## [v5.9.0 · e90bf2d9](https://github.com/zhuorantiancheng/a6700-precapture/tree/e90bf2d9805e4020ba124bc569d8d75fe571142c) 的实际分工

下文 C = `controller/pilot_precapture_ctrl.c`，S = `capture-hooks/cp_hooks_a6700.S`；E、P 分别为 `capture-hooks/` 下的 `emu_stage4_pipeline.py`、`test_playback_completion.py`（指令回放用例，不是真机记录）。

- **S1 前已就绪。** 仅电子快门 Hi/Hi+。AP 先装 CP 钩子，再配置驱动、触发源（S1、AF-ON 或任选）、时间或张数并读回。原厂按键路径消费触发，CP 对 S1 按下和松开保持同一次准入决定，放行原厂启动或拒绝；按键可能早于 AP 收到配置回执。主钩子表有 **9** 项，另有备份保护，不能按汇编头注释的 4 项估算。见 `README.md:3–12`、C:433–555,616–621,1836–1855,2760–2787,2823–2867；S:854–909,1055–1104。
- **延迟的是拍摄完成，不是曝光。** 对受管的 Timeshift 帧，Stage 4 先做 VDF 显示，暂扣完成回调并过滤早期 `0x1002`；32 槽令牌环只记帧对象和 ID，不存 RAW。Stage 5 补取景读取分支，向原厂队列提交；Stage 6 认领令牌，续做完成而不重复显示。Hi 启动预览可直接走丢弃，不能把每次显示算成可存曝光。见 S:32–33,282–292,366–411,711–745,761–765；E:867–879。
- **淘汰和取消也要完成。** 原厂窗口先裁剪，再按 RAW 权重和余量追加异步淘汰；40 留 5 用例弃前 35。仅松开触发键走取消事件，未选帧按 class 6 归还 RAW，仍各完成一次，不走 ARW 保存。因此 `DROP` 不等于立即腾出槽，完成回调也不是存片回执。见 S:459–485,559–562,629–641；E:881–894,926–944。
- **S2 是原厂选帧事件。** 回放以全按帧号和时钟按窗口选帧，首张/续张走 class 4/5，接后续连拍。E 的全按测试直接调用出队，不能单独证明实体按键接通。P 还覆盖首次排空后带快门标记的在途帧仍获保存；队列空不等于批次结束。AP 批次观察只读，另在稳定空闲时校准 RAW 计数基线。见 P:299–313,740–794；S:1138–1158；E:766–772,897–922；C:3382–3392,5133–5196。FX30 仍须独立证明全按前曝光与 ARW+JPEG 成对落盘。

## 版本、实测与许可

- [公开仓库](https://github.com/zhuorantiancheng/a6700-precapture) 的 v5.8.2 `3f4b4c51`、v5.8.21 `c04fc711`、v5.9.0 及 main `25a8f1af` 源码和文档均未见 FX30 目标（各版 `README.md:1–5`；main 相对 v5.9.0 仅 README 变化）。本地 `../../upstream/community.json:27–43` 也仅列 ILCE-6700 2.00；ABI v2、CP UIPC v4 是前提，不是机型兼容证明。照片队列不提供视频编码源；[视频预录](README.md)不在当前照片模块的发布范围。
- **有旧版实拍，不能外推。** `docs/field-receipt-v5.7.3/FIELD-RECEIPT.md:12–16,27–32` 报告三批 S1→S2 和回看，首批 5+3，后两批预拍各仅 2 张，跨批计数漂移。`docs/v5.9.0/REPORT.md:3–13` 的机身日志是 v5.8.43，只有缓存、排空和回放，无全按存片；最终 v5.9.0 仍待实机复测。
- **只复用有明确授权的部分。** `NOTICE.md:3–18`、`menu-ui/LICENSE:1–13` 明示 Pilot v0.2.0 ABI 基线及菜单框架的 MIT 来源；复用可追溯的 MIT 原件须保留版权与许可声明。不能把它扩到整仓、作者新增代码或其他 Pilot 版本（本地 `../../upstream/LICENSE:1–3` 为 GPLv3）。未见控制器、容量算法源码、CP 钩子、测试或载荷的通用移植/再发布授权；旧版 `NOTICE.md`（v5.8.2:16、v5.8.21:18）还限个人学习与科研自测。仅参考行为和验收条件，独立实现；复用未明确授权部分前先获许可。

## FX30 6.01 对照结果（原件 + SDB 只读）

**不能原样部署。** 在 FX30 原件上逐一比较上述九个位置要求的原始指令，同一 VA 下 **0/9** 符合。α6700 用帧对象 `+0x210` 作帧标识、`+0x218` 作模式；[FX30 的 `+0x210` 是 CapMode](still-cp-static.md)，曝光编号在 `+0x208`。这排除了直接使用原包，不排除另有同等功能的不同实现。

[AP 工具](../../tools/photo_ap_static.py) 只接受上游清单对应的原厂 `appFw.so`。核对 `.rela.dyn` 和从 VA `0x4178920` 起的 5,407 项名称（24 字节/项，ID 0…`0x151e`），按 ID 和类型连接 `0x4a48380` 起的 3,765 项存储描述符（40 字节/项，排除哨兵）。有效名称中没有 `time_shift` / `timeshift`、预拍或预录的同名匹配。漏掉同义词或仅存在于 CP 内部的状态仍有可能。

| α6700 控制器的参照 | FX30 同编号含义 |
|---|---|
| `0x4ab` `setting_time_shift` 及相邻项 `0x4ac / 0x4ad` | 斑马线显示、斑马线级别、对焦模式菜单拨盘。`0x4ab` 是源码中声明的参照，不是证实可用的启动开关。 |
| `0x1b3d` `timeshift_prohibited` | 超出该表。α6700 控制器把它用于附加禁止检查，不等于它能启动预拍。 |
| `0x1003 / 0x1006` LOCK / CAP | `is_valid_different_set_for_still_movie_selecting4 / 7`，本组存储描述符中无这两项。FX30 的 LOCK / CAP 为 `0xd7b / 0xd7e`，见[输入核对](still-input.md)。 |
| `0x15e` 拍摄来源 | `root_dataset`。FX30 的 `s2_trigger / is_s2_on` 为 `0x153 / 0x154`，不能代替曝光事件。 |

**复核**（仓库根目录；`$appfw`、`$cp` 是两份原件，`$header` 是另行提供的社区 v5.9.0 `capture-hooks/cp_hooks_a6700.h`，不编译、不执行、不打包）：

```powershell
python -B pilot/tools/photo_ap_static.py $appfw
python -B pilot/tools/photo_cp_static.py $cp --a6700-header $header
python -B -m unittest discover -s pilot/tools -p 'test_photo*.py'
```

真机仅经 SDB 读取，前后录像状态均为 STBY。`pilot/local/modules/precapture/research/live-ap-*.jsonl` 记录 LOCK/CAP getter 核验后的 11 项模型元数据及名称抽查、其中 9 项描述符的类型/ID、偏移和长度核对；不比较运行时重定位指针。`live-flow-*.jsonl` 另核对 [AP 成片链](still-ap-flow.md) 6 段、[CP 读出及开发链](still-exposure-flow.md) 12 段原厂代码，均一致。CP 入口符合上游，处理程序符合[本项目的历史版本](still-cp-static.md)，不是上游原版。这是运行内存局部比对，不是路径执行记录；未触发曝光、读取照片或替换模块。
