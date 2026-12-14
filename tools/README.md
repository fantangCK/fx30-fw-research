# tools/ — FX30 脚本索引

## 真机相机工具（USB 连接真机，RAM-only 纪律）

| 脚本 | 用途 |
|---|---|
| `fx30_cl_capture.py` | **CL（Creative Look）参数捕获**：部署只读 helper 到真机服务分区，读取 8 个 CL 相关 CP 内存区（lmat/chroma 运行时表 + 描述符扫描区 + matrix/sizetable/records），离线扫描 U0D 矩阵链和 gamma 曲线。`plan`/`pin`/`capture`/`analyze` 四命令。helper 构建见 `clcapture/build_clcapture.sh`（WSL）。依赖 `.venv`（pyusb + pycryptodome）。 |
| `fx30_ramfx_og50p.py` | FX30 6.01 PAL XAVC HS 4K 50p OG 主机流程：复用上游 kit 的单会话检查和 L5/L16/S16，使用 SHA-256 固定的 N100/N101 编码器载荷。`apply --dry-run` / `apply --selftest` 为离线检查，`apply` / `putback` 为交互式真机流程。详见 `ramfx/README.md`。 |
| `fx30_open_gate.py` | OG 工具包装 |
| `fx30_tool.py` / `pdt_*.py` | PDT 服务协议读写工具 |
| `fx30_burst_write.py` | 连拍补丁真机写入 |

## 固件离线分析/补丁

| 脚本 | 用途 |
|---|---|
| `patch_appfw_rawmenu.py` | RAW 菜单补丁器（5 字节等长，结构校验） |
| `firmware_menu_patch.py` | 菜单补丁通用逻辑 |
| `qemu_firmware.py` | QEMU 固件导入辅助 |
| `arw_check.py` / `check_env.py` | ARW 校验 / 环境检查 |

## clcapture/ — CL 捕获 helper 源码区

- `fx30_clcapture.h`：生成的捕获头（8 个区域定义，kit 坐标系）
- `build_clcapture.sh`：WSL 内构建，`aarch64-linux-gnu-gcc`，链接 guest libsencore.so
- `libJit_clcapture.so`：构建产物，当前 pin `514c6b20e5e5ec38d0e928215c10dac9db180c53f26f64d9fd4836373c62bedc`（54752 字节，在 65520 单次上传上限内）

## 纪律

- 一切真机写入遵循 RAM-only：helper 经服务分区加载一次，会话内删除，无 flash 写入
- capture 前必须通过 kit 自检模拟（脚本内置，自动执行）
