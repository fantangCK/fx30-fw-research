# Pilot QEMU 移植要点

本文只保留在 FX30 6.01 QEMU 中复现 Pilot 加载和菜单链所需的稳定结论。它不是真机安装指南。

### Pilot 入口冻结（2026-12-13）

独立 Pilot initrd 冷启动后，在 44/56 的 Pilot 行按确认可复现。旧版和新版 OG 模块均出现确认键释放超时。Pilot 专用观察器接收边界校验通过的独立 GUI 模型消息后，拒包消失，入口冻结仍在。

QEMU GDB 捕获到确认后的首个异常为用户态 SIGSEGV。FX30 6.01 的 appFw+0x1dd2824 执行 `ldr w0, [x0, #0x9c]`，其中 x0 为 0，x1 为 Pilot 菜单组 0x535。调用点 appFw+0x1dc7d00 将菜单条目的描述符指针传给该函数。随后捕获到内核向应用线程发送 SIGSTOP，因此串口和 QEMU 仍可响应，应用画面和确认键释放停住。启动器现从同一份源码重编 Pilot 框架与菜单模块，并安装到本次测试镜像。复测确认键按下和释放均成功，实际打开了模块列表、opengate 视频模式页及 Oversampling 子菜单。

## 已验证链路

QEMU 中已验证：

1. 框架从固件侧加载。
2. SD 卡模块清单被读取。
3. `menu_ui` 插入原厂 `操作カスタマイズ` 页。
4. Pilot 子菜单、模块详情、模块开关界面和返回导航可用。
5. 按键按下/释放均被消费。

## 必要技术条件

1. **使用修正后的上游源码。** FX30 的菜单组、列表和详情 ID 与 a6700 不同。官方早期 release 错用 a6700 值，不能直接用于 FX30。
2. **4 KiB 页对齐链接。** 使用 `-Wl,-z,max-page-size=0x1000`。
3. **QEMU FAT 使用 8.3 短名。** 清单为 `modules.jsn`，模块文件名类似 `MENUUI.SO`。真机仍使用长名 `modules.json`。
4. **glibc 符号版本兼容。** 相机 glibc 较老，编译产物不能引用 GLIBC 2.34+ 符号。检查：

   ```bash
   objdump -T module.so | grep -o 'GLIBC_2\.[0-9]*' | sort -Vu | tail -1
   ```

5. **rootfs 不留旧模块副本。** 旧二进制可能抢先加载并掩盖 SD 卡版本。
6. **构建入口。** 使用 `pilot/modules/qemu/build-sd-modules.sh`；它复制上游工作树并施加 QEMU-only 适配，不直接修改上游源码。

## 模块边界

`pilot/modules/` 中的模块都是运行时内存补丁，不直接修改磁盘上的固件文件：

| 模块 | 作用 | 状态 |
|---|---|---|
| `raw` | 15 个产品门控字节，与 v2 三槽 RAW 菜单补丁一致 | 使用同一 memory-patch 机制；出片未验证 |
| `burst` | 7 个产品门控字节，并修正启动后已复制的 runtime support/inhibition 状态 | QEMU 用户操作链已验证；真实帧率未验证 |
| `cardspeed` | 运行时补丁 libmpr 媒体速率检查 helper | 实验模块；录制行为和真机兼容性未验证 |

`memory_patch` 会校验原字节预期值；固件不匹配时应表现为冲突日志，而不是 stray write。如果测试镜像已经静态打补丁，运行时门控字节本来就不是原厂值，不能再用字节翻转证明模块生效。

### burst 的 runtime 状态

静态 burst 补丁在 appFw 初始化前就存在；Pilot 模块是在启动过程中后应用。appFw 启动时会把产品支持记录复制进 runtime map，并计算 inhibition。只补 `.rodata` 源记录会出现菜单行可见但 ENTER 仍被拒绝。

`burst` 模块按原固件语义先撤销旧产品列贡献，补丁源门控字节并修正已复制的 runtime map 节点，再重新加回贡献。它不清空其他运行时互斥状态，也不替换原 validity callback。QEMU 中 Continuous Shooting 可 ENTER 提交，Drive Mode 父页可显示 `Cont. Shooting`；实际帧率、CMOS、成片和跨启动持久化仍未验证。

## QEMU 环境性崩溃

guest 可能在启动或长跑时触发 `mm/slab.c:2984` / `cache_alloc_refill` 并进入异常监视器。空清单、无框架或无相关模块的对照也可能出现同类问题，因此它是 QEMU/索尼内核组合下的环境性竞态，不能直接归因于 Pilot。

实用对策：

- 每次实验前完整重启 WSL。
- 单实例运行。
- 崩溃后杀掉实例重试。
- 不在 guest 内枚举 `/proc` 作为常规验证路径。
- 用串口日志、帧和宿主侧内存扫描交叉判断。

## 验证边界

QEMU 成功不代表真机兼容。真机还需要确认：

- 框架安装方式和固件版本匹配。
- SD 卡长名、目录结构和模块哈希正确。
- 菜单行为、设置持久化、实际拍摄/录制效果分别验证。

## 真机 artifact 全真模拟（2026-12-25）

`pilot/modules/qemu/simulate-real-injection.sh` 用**真机原样 artifact** 在 QEMU 复现注入结果：
pristine stock appFw + 真实 DT_INIT 补丁（输出 sha256 = 真机目标 7bc8582f…，逐字节一致）、
官方 pre-release 框架 9785c8de（未打 nop，机型隔离检查完整）、真实 sync/device 模块构建。
唯一适配：QEMU-only 副本里文件名字节覆写（modules.json→modules.jsn 等长 NUL 填充），
不改任何代码/偏移/逻辑。适配后哈希：框架 166d0afc…、menu_ui a1d33122…。

验证结果（run: menu-runs/pilot-real-20261225-215600-VjE4）：
1. 框架经 boot hook 加载（/usr/lib/pilot_fx30.so LOADED，maps 可执行段在位）。
2. 卡清单读取成功，6 个真实模块全部被加载并报告启用。
3. **机型隔离检查合法通过**——证明真机不需要 nop 补丁框架。
4. 操作カスタマイズ 44/56 页出现 Pilot 行；子菜单列出 menuui/opengate/playback/checks 等全部 On。
5. 按键按下/释放正常消费，无冻结；无 slab 崩溃。

边界：CP UIPC v4 不可在 QEMU 验证（无 CP 执行）；USB 服务传输链不可模拟；
模块功能级行为以 2026-12-13 同源构建验证为准。此模拟验证的是注入链路正确性 +
框架/模块二进制兼容性，不构成真机功能证明。
