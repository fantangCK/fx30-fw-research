# RAMFX 服务通道分段上传研究（静态，2026-12-13）

## 结论

现有 `SET_FILE2` 一次写一个完整文件；`/tmp/jiritsu/libJit.so` 写完即触发
`dlopen()`。因此不能把大 `.so` 切片后反复写到这个路径，期望相机自动追加。
可行的候选架构是**先上传数据分片，最后上传小型触发库**。这仍需在 FX30 6.01
上验证普通文件的写入和读回；当前没有真机分段上传成功证据。

## 已知链路与限制

- 当前 RAMFX runner 在 `tools/fx30_ramfx_menu.py` 拒绝超过 65,520 字节的
  `ramfx-menu.so`；该阈值取自 CT6 的单次 Erlla 上传包上限。63,520 字节
  是 R6 的构建大小，距离上限还有 2,000 字节。
- CT6 发出的写请求是 `SET_FILE_PATH` (`0x400f`) 选路径，接着
  `SET_FILE2` (`0x4010`) 发送 `00 ff 00 + 全部文件内容`。现有 guard
  只允许一次写入、唯一预置 SHA-256 和固定的 `libJit.so` 路径。
- CT6 模拟器把 `SET_FILE2` 建模成整文件替换；仅写入 `libJit.so` 时
  才执行加载。这是模型行为，不能替代 FX30 6.01 实机验证。
- 已有 A6700 Jiritsu 客户端先写 `stage.so`，读回 SHA-256，再写
  `libJit.so` 触发执行；它证明相近通道存在多文件流程，但仍不是 FX30
  的实测结论。
- `/tmp/jiritsu` 在服务 flash 分区。分段方案会增加临时 flash 写入量；
  `/tmp_wbshd` 是用于组装模块的易失 RAM 盘。

## 候选协议

1. 主机预检相机型号、固件版本、当前 `libJit.so`、结果文件和所有预定分片名。
   遇到未知残留时停止；每个分片名、长度和 SHA-256 都固定在本次清单中。
2. 将完整 `.so` 分成不超过 60 KiB 的分片，按序写入
   `/tmp/jiritsu/ramfx-00.part` 等固定名字。每片写后用 `GET_FILE2`
   读回并比较长度和 SHA-256；任一失败，不发送触发库。
3. 发送不超过 65,520 字节的小型 `libJit.so`。其构造函数只在
   `im.elf` 中运行：按清单读取全部分片，在 `/tmp_wbshd` 组装完整
   ELF，校验总长度及嵌入的完整 SHA-256，再 `dlopen()` 组装文件。
4. 完整模块沿用当前构造函数的 appFw preimage 校验、安装与自引用 pin；
   小加载器读取完整模块写出的 `install PUBLISHED` 结果后，才报告成功。
   `dlopen()` 同步返回后，可删除组装文件；完整模块已经完成自引用。
5. 主机读取结果，随后先删除所有分片并逐个确认，再删除
   `libJit.so` 并确认。任何异常都尝试清理所有本次已知文件；中断后的
   下一次运行按 SHA-256 检查残留，绝不覆盖未知文件。

## 实现边界

- 修改 RAMFX 自己的 runner 和 guard：允许清单内的多次 `SET_FILE2`、
  对每次写入绑定路径、长度与摘要；继续拒绝其他路径和未列出的请求。
  不修改 `pilot/` 或上游 CT6 权威文件。
- 小加载器只负责组装、SHA-256、`dlopen()` 和结果报告。完整模块自身
  仍负责原有菜单安装与 pin。必须确认两级 `dlopen()`/`dlclose()` 下
  已安装菜单在外层返回后继续存活。
- `GET_FILE2` 每片读回需验证相机实测返回长度；60 KiB 只是预留
  包头空间的候选分片大小。相机端分片数量、总大小、服务分区剩余空间
  也要设置上限，防止清单或路径异常造成无界写入。
- 删除 `libJit.so` 后是否导致服务分区卸载，现有同族调查有过记录；
  因此先删分片，再删触发库，并在实测时确认 FX30 6.01 的挂载行为。

## 验证顺序

1. 纯 Python 模型验证：多片正常传输、片段丢失/篡改、短读短写、重复
   和乱序、已有未知文件、中断恢复、删除失败均不能触发安装或覆盖。
2. QEMU 服务生命周期验证：小加载器组装后的完整 `.so` 报
   `install PUBLISHED`、`pin self-reference+nodelete`，外层 `dlclose()`
   后菜单仍可用；失败时无菜单发布且 RAM 盘组装文件被清理。
3. FX30 6.01 真机先做普通分片文件的写入、读回和删除验证；确认
   `libJit.so` 未写入时不会触发执行，且清理后无残留。之后才试完整
   加载流程。真机验证需单独安排，不能由模拟结果替代。

## 暂不采用的捷径

- 提高 `LIB_MAX`：这里只是客户端限制；相机服务缓冲和 USB 处理上限
  没有实测，不能据此断言大包可用。
- 对 `libJit.so` 连续写片：现有命令按整文件写，且每次写完即尝试加载。
- 把几个独立 `.so` 逐个触发：适合真正独立的功能模块，不能自动解决
  一个大 ELF 的段、重定位和初始化依赖。

## 静态来源

- `tools/fx30_ramfx_menu.py`：`verified_lib()` 的 65,520 字节检查。
- `reference/fx30-open-gate-test/windows/tools/camera_tests/CT6_memory_read_check/ct6_level1_run.py`：
  `LIB_MAX`、`rules()`、`Guard`、`body_run()`、`SimCamera._handle()`。
- `reference/wildcard/runner/third_party/firehydrant/jiritsu.py`：
  `Channel.run_module()` 的 stage 写入、读回、触发顺序（A6700）。
- `reference/fx30-senser-map/docs/07-jiritsu-breakthrough.md`：
  服务分区 flash 与删除后卸载的同族记录。
- `ramfx/modules/menu/native-menu.c`：当前服务构造函数的自引用 pin。
