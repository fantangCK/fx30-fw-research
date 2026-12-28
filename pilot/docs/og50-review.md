# FX30 6.01 · PAL HS 4K OG 50p 重启排查

卡上 pilot_opengate.so `ed0c09b784d71a40001aabc0ca170388d604c6c70c8975799626ff8413f574fe`。模块日志 05:28 准备失败 -90；05:38 第二次进入成功，原设置 region=1 fmt=6 fps=1 q=12（PAL HS 50p 150M 420），目标 fmt=6 fps=1。主日志 05:58 退出回放状态页，随后下一次 Pilot startup。没有 REC 时刻质量快照、崩溃栈或对应成片，不能把进入时设置当成崩溃时读回。历史 -92 在另一轮，不与本次合并。

## 假设与候选

`gen_fx30_vm_tables.py` 使用 ogfile2560_hs_s_fx30_v2，15 条 23.98p、14 条 25p，没有 50p。对照本地 fx30-senser-map 第 23 篇及 research-log/48：6.01 HS 420 50p 在补 p50 组后有成片。缺失 p50 是优先验证假设，非已证根因。

独立构建 `PILOT_OG50_LAB=1`，只在 4K OG、PAL、HS、50p 使用扩展表，PAL 切换编码须先回标准。参考 fx30-open-gate-test 0d61ef3 的贡献表，仅取 mp_av（不使用 6.00 libmpr）。所有前像匹配本地 6.01，无法据此证明等价 N100。保留 420 限制，禁止同时启用 order/HS profile/Proxy 实验。默认不启用。无后台重放。

- `python3 pilot/modules/opengate/gen_og50.py /path/to/av-cam.bin` 输出应与 og50_data.h 一致。
- `test_og50.c` 对原厂镜像私有缓冲区测试 475 写入点、31 个校验点、旧表混合、越界、重复及完整还原；`test_og50_mode.c` 验证路由与质量白名单。
- 独立候选 `pilot/local/build/og50-lab/pilot_opengate.so` SHA256 `a0c5178e0e85142f8251d5b26f9c42e2b56d3820605760f5317aab349d05987a`。冻结构建副本关闭实验时与卡上二进制一致。工作区另有并行视频读回修改，不包含在此候选。未写卡。
- 未验收：真机编码、暖启动、休眠恢复。验收需要有原厂对照、3840×2560 50/1 HEVC 420 10bit 文件、完整帧及无异常重启；不以 XML 或仅进入菜单判定。异常后停止，保留日志，不自动重试。回退用原模块及其原校验清单，断电冷启动恢复 RAM。
