# tools/ — FX30 脚本索引

## 真机相机工具（USB 连接真机，RAM-only 纪律）

| 脚本 | 用途 |
|---|---|
| `fx30_tool.py` | 主机工具入口：`og`（Open Gate kit 包装）、`--setup-only`/`--env` 环境初始化与检查 |
| `pdt_common.py` / `pdt_inspect.py` / `pdt_lossless_raw.py` | PDT/BK4 服务协议：只读探测、快照对比、无损压缩 RAW 写入与快照恢复 |
| `fx30_burst_write.py` | 连拍补丁真机写入（`burst`/`single`，其他 preset 需 `--experimental`） |
| `fx30_cl_capture.py` | **CL（Creative Look）参数捕获**：部署只读 helper 到真机服务分区，读取 8 个 CL 相关 CP 内存区（lmat/chroma 运行时表 + 描述符扫描区 + matrix/sizetable/records），离线扫描 U0D 矩阵链和 gamma 曲线。`plan`/`pin`/`capture`/`analyze` 四命令。helper 构建见 `clcapture/build_clcapture.sh`（WSL）。依赖 `.venv`（pyusb + pycryptodome）。 |
| `fx30_ramfx_og50p.py` | FX30 6.01 PAL XAVC HS 4K 50p OG 主机流程：复用上游 kit 的单会话检查和 L5/L16/S16，使用 SHA-256 固定的 N100/N101 编码器载荷。`apply --dry-run` / `apply --selftest` 为离线检查，`apply` / `putback` 为交互式真机流程。详见 `ramfx/README.md`。 |
| `fx30_hd_os.py` | 通过 USB kit 执行 reference 侧 FX30 6.01 HD 超采样步骤 |
| `fx30_adc14_test.py` | ADC14 测试编排器（fx30.py 主菜单 6→4→6）：驱动 `tools/adc14/` 的一次性 USB helper（known-answer 检查、SHA-256 pin、读回、会话内删除） |
| `fx30_open_gate.py` | OG 工具包装 |
| `fx30_driver.py` | Windows USB 驱动管理（只查 PnP，不打开相机句柄）；另有 `uninstall-libusbk.ps1` |
| `fx30_display.py` / `fx30_i18n.py` / `fx30_terminal.py` | 会话显示与国际化：紧凑中英双语步骤显示、翻译表、终端着色 |

## RAMFX 分块包与内存实验

| 脚本 | 用途 |
|---|---|
| `fx30_parts.py` | RAMFX 包离线分片与读回（61440 字节/片上限） |
| `fx30_chunked.py` | 分块服务传输：pin 分片、逐片读回、trigger、清理 |
| `fx30_ramfx_menu.py` | 分块 RAMFX 的结果解析与模拟器；legacy 清理 |
| `fx30_cp_raw_mode.py` | 在本地模拟 CP RAM 中运行 FX30 6.01 RAW 模式 selector（配合 patched CP 镜像 sha256 pin） |
| `test_fx30_chunked.py` / `test_fx30_parts.py` / `test_fx30_driver.py` / `test_og4_50p.py` / `test_pilot_flash_flow.py` | 上述链路的 host 测试 |

## 固件离线分析/补丁

| 脚本 | 用途 |
|---|---|
| `patch_appfw_rawmenu.py` | RAW 菜单补丁器（v2 三槽 15 字节等长，结构校验；可与连拍补丁链式组合，见 `docs/6-raw-menu-patch.md`） |
| `firmware_menu_patch.py` | appFw.so 离线菜单补丁通用逻辑（只读写本地文件） |
| `qemu_firmware.py` | QEMU 固件离线提取：BODYDATA.DAT → 解密 FDAT → 选择性 tar 成员 → ext4 文件 |
| `cp_raw_static.py` | CP 6.01 只读静态检查（CLI 地址为十六进制 VA） |
| `arw_check.py` / `arw_tag_lab.py` / `check_env.py` | ARW 校验 / ARW TIFF tag 实验（只写副本）/ 环境检查 |

## 子目录

- `arw/` — ARW 位深验证工具链（`verify_arw_bitdepth.py`、`sony_arw*_verify.c`、`build_arw_verify_tools.ps1`），详见 `arw/README.md`
- `adc14/` — ADC14 helper 源码与 pin：`adc14_check.c`、`gen_adc14.py`/`emu_adc14.py`、`pins.json`、`libJit_adc14_*.so` 构建产物
- `clcapture/` — CL 捕获 helper 源码区：`fx30_clcapture.h`（8 区域定义）、`build_clcapture.sh`（WSL，链接 guest libsencore.so）、`libJit_clcapture.so`（pin `514c6b20…bedc`，54752 字节，在 65520 单次上传上限内）

## 纪律

- 一切真机写入遵循 RAM-only：helper 经服务分区加载一次，会话内删除，无 flash 写入
- capture 前必须通过 kit 自检模拟（脚本内置，自动执行）
- 固件修改部署到真机前必须清理 WBI；写入命令一律要求 `--yes` 且先 `--dry-run`/`probe`
