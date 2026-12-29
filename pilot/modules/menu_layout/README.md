# FX30 Menu Layout · 菜单布局

这是 Pilot V3 的可选显示模块。**位置指菜单里的顺序**，不是取景画布坐标、Sony 菜单位置或 DSO 加载顺序。它只能排列已有页面、已知模块和 FX30 自定义菜单行，不能加载代码、创建动作、切换模块、改选项值或改动 `modules.json`。不向卡写布局。

## 全页布局 v2

[layout.json](layout.json) 是完整可编辑模板。`groups` 排首页，`modules` 排模块管理。九个 `<分组>_items` 数组排分组内的行，`grid_items`、`framing_items`、`style_items`、`presets_items` 分别排构图首页、画幅、样式、预设与微调。只需移动数组中的 ID，不能跨页搬动动作。未列出的行按既有块优先级和内置顺序补齐，未注册的项在精简模式下隐藏。比如 `"settings_items":["manage","reload"]` 把模块管理和重载放到前两行。恢复入口始终保留。

模块管理按上游 MenuUI 的规则进入：有注册项则打开完整选项页，末尾保留模块信息与加载开关；无注册项则直接进入详情。不拆分或重新排列 Pilot 原生模块的内部选项、枚举值和回调。USB 实验控制项缺一时仍不开放该页。仅本机新增的构图四页允许行级排序。显示排序不写注册表、不重排启动清单。原厂 Sony 页面不参与。

### LCD 校色预览（v2）

在现有 `layout.json` 中修改下列字段，其他字段无需改变。`lcdcal_visible` 默认为 `true`，改成 `false` 只隐藏「回放与显示」快捷入口，不停用模块或关闭正在显示的色卡。需要关闭时仍可进入模块管理。`lcdcal` 是逻辑行，不是启动模块名；独立和 Canvas 内嵌版共用同一布局。

```json
{
  "version": 2,
  "lcdcal_visible": true,
  "playback_items": ["aspect", "status", "lcdcal", "recovery"]
}
```

## 调整方法

1. 配套构建使用 `PILOT_MENU_LAYOUT_LAB=1`。未启用时包内没有布局模块，首页按上游模式显示版本信息和模块清单，无分类编号。最多 15 个模块不翻页，16 个模块按 14 + 2 分页。启用后使用模块专属路径 `/pilot/modules/pilot_menu_layout/layout.json`，不是同目录的 `config.json`。见[随包样例](layout.json)。
2. 编辑布局副本。初始化时读取一次；上游式首页选 **菜单布局 → 重载菜单布局**，自定义首页选 **Pilot 设置 → 重载菜单布局**。返回 Pilot 首页才应用新顺序，并按新顺序重编号，不在正在操作的选择器中换行。不要在设备运行中拔卡。
3. **Pilot 设置 → 临时恢复默认布局** 仅本次运行切回上游式模块列表，不覆盖文件。要长期恢复，禁用布局模块或使用 `{"version":2}`（仅版本号，兼容 v1）。已启用且保留随包示例的卡仍会加载九组布局。初次缺失/无效回退上游式列表；重载失败保留上一份有效布局。不注册布局模块时两项自动消失。

```json
{
  "version": 1,
  "compact": true,
  "groups": ["monitoring", "photo", "looks", "cooling"],
  "modules": ["monitor", "grid", "looks", "fan", "checks"],
  "monitoring": ["grid", "monitor", "checks"]
}
```

- `groups` 调整首页；`modules` 仅调整「模块管理」。每个数组里列出的优先，没列出的按原来的相对顺序补齐。某个包没有安装的已知模块不会因此被启用。管理页仍可查看未启用模块。
- 同名分组字段调整该分组内的模块顺序，不把动作搬到其他分组，不改变模块内部的选项顺序。比如 `"cooling":["checks","fan"]` 把温度信息排在风扇前；`"monitoring":["grid"]` 将构图子页放在示波器前。v2 的行级优先级高于模块块；不能通过 JSON 删除管理及恢复入口。
- `compact` 为 `true` 时隐藏未注册行、空组和未实现的占位项；已注册但暂时无数据的状态行仍显示。默认 `false`。仅影响 Pilot V3，SigmaUI 快照仍按原模块标识查询。
- `version` 为整数 `1`（兼容旧文件）或 `2`（允许 `*_items`）。最多 2048 字节，UTF-8 无 BOM，标识符使用下列 ASCII 小写名，不含 `pilot_` 或 `.so`。重复键、重复项、未知名称、错误分组、转义、注释、尾逗号或尾随数据整份拒绝。

| 首页 ID | 可指定的组内模块 |
|---|---|
| `video` | `videomodel`, `usbssd` |
| `looks` | `looks` |
| `monitoring` | `monitor`, `checks`, `grid` |
| `photo` | `precapture`, `usbssd`。兼容旧布局中的 `checks`，不再显示 ADC14 |
| `playback` | `playback`。配套新版可用 `playback_items` 的 `lcdcal` 行调整 LCD 校色预览位置 |
| `cooling` | `fan`, `checks` |
| `wireless` | `sdb` |
| `diagnostics` | `videomodel`, `checks`, `menu_ui`, `usbssd` |
| `settings` | 不接受同名模块块字段；v2 用 `settings_items` 排行 |

`modules` 还接受 `raw`, `burst`, `cardspeed`, `canvas`, `sigma_ui`, `fwverify`, `menu_layout`。如只想将机身监看放第一，使用 `{"version":1,"groups":["monitoring"]}`。

## 原厂功能边界

新增功能先查 Sony ILME-FX30 对应固件的帮助指南，区分照片/动态影像、拍摄/回放及输出限制。原厂有同等功能时不再增加独立 Pilot 入口，原厂菜单保持不动。

- [解压显示](https://helpguide.sony.net/ilc/2220/v1/zh-cn/contents/211h_anamo_display.html)、[快门模式](https://helpguide.sony.net/ilc/2220/v1/zh-cn/contents/211h_shutter_mode.html)和 [Log 拍摄设置](https://helpguide.sony.net/ilc/2220/v1/zh-cn/contents/TP1000887256.html)：不移植反挤压、快门角度、Cine EI / 快速、灵活 ISO。快门半按/全按事件与快门角度不是同一功能。取消离线反挤压预览。
- [网格线类型](https://helpguide.sony.net/ilc/2220/v1/zh-cn/contents/TP1000877998.html)和[标记显示](https://helpguide.sony.net/ilc/2220/v1/zh-cn/contents/TP1000883181.html)：Grid 的机身选择器去掉三分、三分加对角、中心十字、安全区及中心标记独立项。保留黄金分割、四向螺旋、可调行列、双框、偏移、遮幅、样式、预设等扩展。G1 编码不变；旧参考线显示为「原预设参考线」，改选后不再列出。离线编辑器保留 G1 完整字段以便维护旧预设。
- [用户 LUT](https://helpguide.sony.net/ilc/2220/v1/zh-cn/contents/TP1000887258.html)、[识别目标](https://helpguide.sony.net/ilc/2220/v1/zh-cn/contents/TP1000878069.html)：不重复做导入、显示或手动选择入口。独立照片输出、识别轮换等差异需求仍只做本地模型，不作为机身支持声明。

## 本地验证

[SDB 真机更新记录](../../docs/menu-v3.md) `A021B824F2FADA7A`：V3 取消旧版首页重复版本占位，16 个模块均已初始化；首次重启后写入布局，手动重载或下次初始化应用。以下为改动前 15 槽菜单的历史构建记录。`build-sync.sh` 默认 10、加布局 11、再加 Monitor、Grid、SigmaUI 及自动带入的 Canvas 共 15。布局放在原有加载序列之后。默认/布局/组合的 `SHA256SUMS` 摘要前缀分别为 `d642628e2d6ca70d`、`23253d67aa2cde83`、`149d588d3dfe4a09`。编辑配置后原出厂摘要不再匹配；测试自定义文件请用独立副本。

主机测试：`tests/test_menu_layout.c` 检查严格解析及保留上次布局；`tests/test_menu_v3.c` 用真实主机 DSO 和模拟文件接口检查双语、重新编号、回调、选择器、重载、回退、焦点和加载清单不变。`tests/test_grid_module.c` 检查 G1 兼容。只做本地构建，未确认实际机身文件读取、按键、翻页、取景视口、休眠或 WBI 后的行为。无后台重放。
