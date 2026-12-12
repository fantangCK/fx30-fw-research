# QEMU stock：`動画設定` 进入即停止（2026-12-12）

## 结论

FX30 6.01 官方 appFw 在 QEMU 中经 `画質/記録 -> 動画設定` 按 ENTER 时，
即使完全未安装 ramfx/pilot enforcement，也会让 im.elf 进入 `State: T (stopped)`。
因此 `動画設定` 不能作为 QEMU 中验证 fps、码率、420/422 或菜单行隐藏的原生入口。

## 对照证据

Run：`pilot-og-20261212-125715-l3f3`（stock 对照；run 名来自当时的 pilot 测试 harness，但未执行 `/tmp/pilot-og-apply`，enforcement 未安装）：

- 导航键 ENTER press：`rc=0`
- ENTER release：`rc=1`
- im.elf pid 230：`State: T (stopped)`，`Threads: 195`，`SigQ: 193/13961`
- 后续 `/tmp/fx30-key.request` 保持 HELD，按键不再被消费

此前 patched run 中出现的同类停止不能再归因于 row hiding、setter hook 或 monitor。

## 对 ramfx 的意义

- QEMU 菜单实验可以验证菜单结构、setter 读回和 AP 侧状态机；
- 涉及 `動画設定` 的原生视频设置子菜单会触碰缺失的视频/编码后端，属于 QEMU 硬边界；
- 不要把该路径的假死当作 ramfx 菜单补丁回归失败；
- 真机菜单行为不能从该 QEMU 结果外推。
