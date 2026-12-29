# Pilot FX30 菜单 V3（设备构建）

当前开发入口：设置 → 操作自定义 → Pilot（组内第 13 项）。九组菜单继续在此入口下开发。独立分组迁移见 [Pilot TODO](../TODO.md)。

`tools/build-device-menu.sh` 对冻结 SDK 临时副本应用 `menu_v3.py` 和 `menu_v3.inc`。不用 JSON 定义菜单；OPD-only 清单移除旧帧探针。旧 V2 评审稿不参与构建。

当前九组菜单：01 视频设置 → 02 创意外观 → 03 监看工具 → 04 照片功能 → 05 回放与显示 → 06 散热管理 → 07 无线调试 → 08 系统诊断 → 09 Pilot 设置。USB 存储诊断 +2，USB SSD 只读诊断 +7（旧版 +4），独立 Host LAB 再 +2，英文/中文切换沿用 Pilot 语言项。版本在 09 → About Pilot。独立“扩展功能”组已移除；RAW 文件类型和连拍仍在 09 → Module Management 中进入详情和加载开关，开关表示加载配置，不是实时状态。

01 末尾按注册项显示 SSD 外录状态、USB 角色与磁盘、SSD 设备信息和传输链路，新版追加供电状态、总线枚举、外录预检（按确认读取，不会启动录像）。03 仅保留测光示波器、测光曲线、OPD 数据源与温度显示，04 新增预拍摄状态。两模块的接口与未接入项见[监看与预拍摄验收记录](monitor-precapture.md)。

08 系统诊断基础 14 行：Video Pipeline、Encoder Status、Sensor Status、ADC14 Status、RAW Menu Slot、CP Communication、CP Probe、ADC14 Echo Test、LCD Calibration Table、SDB Diagnostics、Highest Thermal Zone、Next Thermal Zone、Sampled Peak、Export Logs。CP Probe 和 ADC14 Echo Test 是显式高级诊断，不是被动只读摘要；CP Probe 曾在真机验证中触发重启，ADC14 Echo 只允许同字节回写测试。不了解后果时不要点击。

绑定通过模块名和注册项名称查找原对象，显示行号仅用于焦点和返回。共享 ADC14 为只读状态；Reset Video Mode 调用现有 Video Mode 的 Standard，不新增重放。Temperature Display 按需开启 CMOS 监看，Peak 包含监看及手动采样，Fan Policy 仅控制 Still Fan。没有设备接口的行显示 N/A，点击无动作。离线监看算法不是实时叠加。自动恢复仅限实验包显式开启的既有单次事务。没有新增远程权限。

验收：Host 检查 9 组行数、14 行诊断、共享项、缺模块、跨模块回调、选择器、重置、语言和详情跳转。待机身确认 14 行诊断页翻页/焦点、确认/取消、返回焦点和长标签。回退需恢复 Pilot 卡原 pilot_menu_ui.so、pilot_checks.so、pilot_videomodel.so 和配套清单，不用整包覆盖数据卡。下文部署记录为历史版本。

视频模式选择顺序：标准、4K Open Gate、5.7K Open Gate（测试）、HD 超采。对应内部 ID 为 0、1、3、2，不可用选择位置代替 ID。默认构建允许选择 5.7K（测试），仍需 Still 模式和回放保护；PILOT_OG57_LAB=0 可显式关闭。允许进入不代表已通过录制或暖启动验收。

Host 检查：语言切换、排序、子页目标、状态刷新、重复构建列表、清单顺序及视频模式映射。待设备侧验证：上下翻页、进入/取消/返回焦点、切换语言后各模块标题和状态对应关系。未验证真机录制或回放。

## 2026-12-28 九组诊断版（本地构建，未部署）

1. 09 Pilot Settings：Language、Startup Notification、OSD Notification、Module Management、Reset Settings、About Pilot。旧语言和启动配置仅作首次默认值；新 `pilot/ui.pref` 写后回读，失败保留运行中偏好，磁盘异常需复查。重置必须在选择器中确认，仅恢复英文和两项通知。OSD 关闭会屏蔽普通 Pilot 浮窗（包括视频故障提示），测试期间建议保持开启。RAW、连拍及全部模块开关统一在 Module Management。
2. 检测：UPM 2/9 分开读取，CMOS 实时显示默认关闭，正常每 2 秒采样，失败清空、退避至 8 秒，3.5 秒过期。Sensor Status 仅验证 CMOS 温度通道。Export Logs 将当前主日志末尾最多 16 KiB 写入同卡 `pilot/log-tail.txt`，覆盖旧导出并回读；分享前检查隐私。不是全部模块日志。
3. 视频：实验包 Remember 仅保存 4K/5.7K OG，标准和 HD 清除 OG 目标。无配置默认关闭，旧 OG1 仅手动。先开启 Remember 再开 Auto Restore，下次初始化才允许原有门控单次事务；手动选择取消待执行任务。记录 `og.pref` 与实况分离。Video Pipeline 反映模块状态，Encoder Status 双读 Sony 档位，不证明成片位深或色度采样。
4. 未接入：六项机内监看（波形、RGB、直方图、伪色、参考线、LCD 校色）、预拍摄及其时长、显示恢复、机身温度。无线页依赖卡一另装的 SDB，包内不包含。默认恢复包禁用视频实验，包含同版 UI 与 checks，不等于原厂固件。
5. 验证：WSL ext4，冻结 SDK 菜单 Host、全量 run.sh（含 lv_temp 与闪光灯离线框架）、实验 recording/og4_av/video_menu/og50_mode、原厂描述表比对、AArch64 和 GLIBC 上限、ZIP CRC 和包内 SHA-256。本次本地包：`pilot_menu_ui.so` f79012e66b8ebef73528a0691affb4d351745ada0bc9790b788d8f9af6ecadd2，`pilot_checks.so` dddad746c0874d1a304e35ab02bd43ded474912b1ad7a674ee40d7ef9043694c，`pilot_videomodel.so` 382ca347deea89959bd1e076906c99c3b165f6fd7a963e386a56acc2719cf460；`unified.zip` 520a6a9d4e64a575151183ec12e171bfae4c06241094d71ccf2d91fd5bc1347f，`default.zip` 64677ba114ce454caed2221d0cf481328da07f0827d981aa500bea0d5296b709。未测真机开机、录制、休眠、回放、14 行诊断页翻页或控件焦点。回退前备份原三 SO、清单和偏好，关闭自动恢复并显式恢复 Standard；不在运行中替换。若旧版会自动读取 OG1，回退前同步恢复对应的偏好备份。

## V3 SD 部署（本地备份批次 20261228-072918-before-menu-v3）

> 历史记录：以下 G:\pilot 部署发生在存储卡角色确认前。当前规则是 G 盘为数据卡，Pilot 部署目标只认 SDB 可访问的卡一；不要再把本节当作 G 盘覆盖依据。

G:\pilot 备份 42 文件逐一比对一致。只更新 pilot_menu_ui.so（0f148007695ec6f9d598c84e9e90c5ee4f56d60fdc07e65993f5fc72f74b659d）、pilot_checks.so（a92b84a56bd478cfb25c0275fa5412bbd300a97eb94fe071e948de006ab9f082）与 SHA256SUMS。卡上 29 条校验全部通过。回退时从 pilot/local/sd-backups/20261228-072918-before-menu-v3/pilot 恢复以上三文件并核对。卡上另有 SDB，保留其独立入口。未启用闪光灯，未改 RAW、OG、回放、模块加载清单或机内固件。

系统诊断 → 最高温区温度：每次按确认重新读取，停留在菜单不轮询。FX30 6.01 在无 Linux 温区时使用原厂 UPM GET（libfan.so +0x39b4，upm.ko +0x24ef0），只取设备 2 CMOS、9 BATT 的半度字段，CMOS 另与 NTC 原始值交叉核对。下一温区轮换有效读数；采样峰值只记本次模块加载以来手动采样的最高值。已移除 CP 候选镜像。真机 SDB 观察到 CMOS 132→133（46.0→46.5°C），无温控写入。

离线图片监看：`python pilot/tools/monitor_preview.py input.png new.png --primary 16:9 --secondary 9:16 --mask 35`（NumPy/Pillow，输出必须不存在）。使用无黑边的有效画面；图像缩小后计算全范围 RGB 近似亮度、伪色和亮度波形，非机内测光或 Log/IRE 标定。无设备构建依赖。实时电脑监看与外录见[实验工具](../modules/experimental/README.md)。

### 风扇控制 → 连拍散热（Still-only）

加载新版 pilot_fan 后，风扇控制只有一个 Still Fan 开关。仅 Still 待机、无热警告时接受请求。On 只给风扇任务发送 Movie 待机的 Off in Rec 事件；Off 重发真实 Still 事件。保留原厂「总是关」选项，不更改所选策略。显示的是最近一次核对的控制器状态，不是电机状态。切模式、热警告或休眠可能使原厂重新接管，回 Still 后需要重新选择。详见 [UPM 取证](fan-upm.md)。

## USB-C 直连存储（第一阶段，只读）

删除机身 01、04 的六个电脑联动按钮和 SDB 控制协议，保留独立电脑工具和机内预拍。`PILOT_USB_STORAGE_LAB=1` 编译独立 `pilot_usb_storage.so`，默认关闭。08 末尾增加 USB Host Status、USB Disk Status，两项按确认键刷新，不后台轮询。未加载时隐藏，不改变前 14 行。

FX30 6.01 SDB 只读观察：`extcon0/name=soc:fusb_otg`，后两次 `USB_HOST=0, USB=1`，UDC `configured`；第一次 UDC `not attached`。已加载 xHCI、usb_storage、sd_mod；未见 USB 根集线器或 sdX 磁盘。`/proc/filesystems` 有 vfat、fuseblk，未列出 exfat，不能据此断定原厂文件系统能力。不能确认当时接的设备、线材和供电情况。

仅通过 extcon、USB 总线、块设备 USB 父路径及 mountinfo 设备号判断，不将内置 NVMe/卡槽当成外盘。挂载标志不表示可持续写入，不能区分 SSD 与 U 盘。未切角色、挂载、测速或接管录制。实机验收：空口、直连硬盘、拔出后分别刷新两项，确认角色、根集线器、设备和分区；未确定安全写入路径前不开放外录、照片外存或视频预录。

Host 已测角色冲突、无设备、多挂载、只读/读写和无效设备号，菜单 14/16 行与 SDB 启动测试通过。WSL ext4 AArch64 GLIBC 2.17。local/ssd-release 的 experiment.zip 基于此前卡一备份，rollback.zip 回退到电脑联动前版本，两包保留当时的 VideoModel，不含密钥。仅恢复对应模块和清单，保留当前配置、素材与更新过的其他模块。未部署或验证新版机身菜单。
