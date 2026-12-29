# RAMFX Still Fan｜FX30 6.01 诊断包

2026-12-29，ILME-FX30 6.01，`2afe9d7` + 本轮工作树。开始时已有 Pilot、安装工具、文档和 RAMFX 播放归档改动。只移植 [2026-12-28 已确认起转的组合](../../pilot/docs/fan-upm.md)：照片待机、原厂 Auto。原记录来自 Pilot，**RAMFX 只通过 host 测试和离线构建，未做 QEMU 冷启或真机验收**。不含机身温度页、取景叠加和 OPD。原正式包与默认导入路径不变。

## 操作与恢复

- 仅 `--diagnostics`：`System → Fan Control → Still Fan`。进入、Cancel 和返回不发风扇事件。首行 `Read Controller` 按确认采样；显示 `Read: Level 0` 或 `Read: Level 7`，再次确认重新读取。数字是**控制器等级，不是转速或持续状态**。
- 上机另行授权。先确认原厂 AP/CP、无 Pilot 或旧 RAMFX、机型与版本匹配。记录制式和原策略，必须已是 Auto；本功能不帮用户切策略。停止拍摄，在照片待机先读 0，再 `On (Auto only)`，复查等级 7 与实际风量，最后 `Off` 复查 0、风量和原厂策略。切模式、休眠、换包之前先 Off。退出菜单不会自动关闭。
- 不确定时不要反复按 On。`Fan not owned` 表示未由当前会话发出，不代停。`Fan output unconfirmed` 表示请求已入队但未证实，停止试验；先只读复查。若迟到的目标已确认，只允许手动 Off 收尾。`Restart Required`、混合状态或无法恢复时停止操作，按原厂方式正常关机，再拔电池冷启动并复查。遇热警告交回原厂，不强制停扇。
- `System → Reset → Reset Effects` 仍是全局恢复，先恢复视频，再在安全条件下撤销本会话已确认的风扇请求、恢复原风扇策略和 Look。只想停扇时用 Off。请求未结清时阻止 RAMFX 切换原厂风扇策略；未确认请求不由 Reset 盲重发。
- 不新增 watchdog、BO/PDT 写入、固件修改或 WBI 写入。电源键休眠/唤醒、WBI 暖启动均不重放，需重新核实模块和实际状态；正常关机后拔电池冷启动移除 RAMFX。连拍、策略切换竞态、热保护接管、休眠、WBI、拔电和实机风量均待独立验收。不能用控制器等级推断降温幅度。

## 证据与复测

[实现](../modules/camera/still-fan.c) 仅使用本机已加载的系统库。离线核对 `upm.ko` SHA-256 `c17c863e08ca40dd5de52b9aa517edd252dc76715e62ec559eb03dd21dee697b` 和 `libfan.so` SHA-256 `c607fc8d3ea3b46ef1082e07c57ba484a910e6841772e638ab5909189942726c`。运行时检查磁盘模块 build ID、已加载控制器路径/段范围/四处指令和 OSAL 接口，不是运行时全镜像校验。AP Auto 行号 0、BO 策略 1、照片 2、录像与热警告均 0。控制器 `(sent,target,selector)` 只认 `(0,0,0)` / `(7,7,2)`。分配事件后重查，入队后最多轮询约 200 ms，再核对门控与读回；多次 GET 不是原子快照，原厂仍可能接管。

WSL Ubuntu ext4，仓库根目录执行，输出用独立空目录：

```bash
gcc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined,bounds \
  -fno-sanitize-recover=all ramfx/tests/test-still-fan.c -ldl -o /tmp/ramfx-fan-test
/tmp/ramfx-fan-test
RAMFX_DIAGNOSTICS=1 bash ramfx/build-camera.sh "$CAMERA_ROOT" "$OUT/dev"
bash ramfx/build-package.sh --diagnostics "$CAMERA_ROOT" "$OUT/diag"
```

- [Host fixture](../tests/test-still-fan.c) 通过：版本指纹与区域边界、菜单行、只读、重复 On/Off、模式冲突、门控变化、外来/混合状态、消息读写故障、队列释放、确认超时、迟到结果、重入和 Reset。另以模拟控制器跑实际菜单分派，检查进入、选择、错误提示、取消、重进和返回焦点。诊断构建同时补齐原先未链接的 `pb-monitor.c`，修正 System 空行和诊断行文字。
- WSL 本轮临时证据 `/root/ramfx-build/still-fan.hNylJG/`。默认构建的菜单和触发器与同工具链 `git archive 2afe9d7` 重建结果逐字节相同；未替换仓库内已发布二进制。未关闭在跑的其他 QEMU 会话，stock / RAMFX 冷启动对照待测。
- 诊断包 AArch64，GLIBC 最高 2.17。`ramfx-menu.so` 158632 B，SHA-256 `e6e88cf705ac12f329e2a39c777af34f6a4422060d257e8efa144dba6187ef8f`；`ramfx-trigger.so` 11800 B，SHA-256 `aa3e3ac2d82f44f709a3802b68f77cc4468b93e2ff50382fd1376e2d1b5fcb4b`。分片 61440 / 61440 / 35752 B。Windows `python fx30.py load-ramfx-chunked dist/ramfx-still-fan-601-20261229 --dry-run` 模拟加载 1 次，服务残留 0；不证明机内成功加载。
