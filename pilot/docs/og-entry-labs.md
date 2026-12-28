# FX30 6.01 Pilot：Proxy / Movie 入口单变量实验

2026-12-28，均默认关，不与内存排列、OG50 或 HS profile 叠加。只构建模块，不是 SD 发布包，未部署。Host 运行脚本 pilot/local/og4-g-20261228-082956/entry.sh；WSL ext4 /tmp/og-entry.Dvxtmu。默认、Proxy、Movie57、排列四组入口策略及视频菜单测试通过，组合编译按预期拒绝，默认完整 Host 通过。四个模块 AArch64，GLIBC 最高 2.17。无 QEMU、实拍或恢复验收。

## 4K Proxy

PILOT_OG_PROXY_TEST=1：仅保留 Sony 已选 Proxy On (0)，两次读取一致、Movie、非 S&Q、现有档位合法才允许；不自动转换规格，不改 Proxy 尺寸、码率或 CP 分配，不在 OG 中切换 Proxy。5.7K、HD OS 未放开。退出 Standard 后再改变 Proxy。风险：代理可能保持 16:9、录制失败或重启；须核对主副文件、同步、持续录制、回放与恢复，不能把入口成功当成双录成功。

## 5.7K Movie

PILOT_OG57_MOVIE_LAB=1：保留 Still，增加 Movie 入口及退出。依据 Patch Kit 709800d5 的 FX30 6.01 body 和 menu.c，核验原厂 appFw.so HS/S 的帧率父项 +0x70 和 +0xa8；只检查当前支持格式。原生可选性不是独立的录制停止信号，不能证明可热切换。保持 Proxy Off、原档位和播放保护。部分失败仍须 Still → Standard；异常时停止，留日志，不反复试写。

## LCD 只读审计

固定 catalogue 两制式中按 <I4s4s> 核对 OG_LCD，30/30 地址、stock 和目标吻合。32 个邻接 guard 中 31 个整项匹配，0x1e2ce8 不整项匹配；上游 ogmenu.py 会剔除状态占用字节，尤其 HDMI，不据此删除 Pilot 守卫。4K 进入时读取 3:2 Playback 开关；5.7K 仍 g_screen=0。未验证刷新、上下黑边、对焦框和反挤压显示；无 LCD 写表变更。恢复：正常使用原构建 Standard 核对 stock 后才可换默认包。
