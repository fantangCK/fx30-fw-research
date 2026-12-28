# 4K OG 阶段 1：FX30 6.01 合成状态审计

只读。WSL 仓库根运行 `python3 pilot/tools/og4_audit.py KIT目录 新输出目录`。固定 Arcane Lantern Patch Kit next-0.3.2 的 709800d5e496ee4fc88fd8f028a53bf0a6723410，GPL-3.0-only，保留原作者及 NOTICE 归属。不是邮件版本认证。旧参考 afc0620e9ffe36bce8e8631a5ac68eafbe87cc4b；gen_fx30_vm_tables.py 输出至临时文件，与现有头忽略行尾一致。

`inputs.json` 保存双方输入 SHA-256、两制式 order、states 和 hooks。精确限定 catalogue blob 39ef6bf17099d6d8f92320f9981e69777231318c。按 ogmenu.py 的 SPANS、IMG0、DOFF、变长 skip/count 解码 Off→状态 1；NTSC/PAL 分别 616/704 个联合范围；code 的开头 8 字节后有 16 字节重定位空档。与 host C 实际头表、排列函数和播放目标 2 比较。CSV 每行一个变化字节，值十进制，地址十六进制，span 从 0 起；0 CP VA，2 av-cam 文件，3 libmpr 相对偏移，16 av-cam 指令，其余为记录模式号+记录内偏移。owner 是 Pilot 恢复方，空白表示对照集无该字节，不代表原厂值为零。只比最终状态，不含独立屏幕选择、守卫、运行时原生设置及其它实验；无共同前像冲突。

|变化字节（相同 / Kit 独有 / 不同，排列实验）|PAL|NTSC|
|---|---|---|
|CP L5|718 / 636 / 22|718 / 1 / 0|
|记录 L5|119 / 23 / 0|120 / 19 / 0|
|CP L16|2 / 573 / 0|2 / 567 / 0|
|av-cam 数据 L19|211 / 344 / 0|211 / 210 / 0|
|libmpr L19|10 / 220 / 0|10 / 220 / 0|

两制式 avdec 指令变化 4 字节相同，Pilot 独立 geometry 另有 209 字节，不能推出全套播放等价。0x3926e8 四个 LE32（十六进制）原厂 000/473/476/479，默认 486/474/477/47a，实验与 Kit 均 477/486/474/47a；默认仅该重叠行三字节不同。是所有 4K OG 共用的排列，不是新增物理内存。59.0/50.8/100.8 MB 非本地测量。PAL 0x830 独有 23 字节；NTSC 0x880 额外 19 字节。不能按镜头猜实际模式。

**blocked**：recipe 未提供 design_build，未找到生成目录的实际 `--tables` 搜索路径及完整输入。需对应构建的有序目录、哈希和逐步表：按 inputs.json 的 order 提供 expected_mp_/expected_ad_、expected_words_、expected_sites_ 头，尤其 ogfile2560_50p、hs8、encmem、zafrec/50、ogsq830、ddxbase cave v2/commit、hdmi32 以及 clipinfo 生成输入。最终合成不能逆推覆盖历史、分配块消费者或分离 S-I；不能把新增字节等同六行。ZAF 条带、特殊读取坏点及启动重启分开验证；不能拆开 cave 与提交点。保留原生 HS50 q8→12、q16→21 和 12/21/26 门控，不开 HS profile。阶段 1 无设备写入，无需恢复；仅放行 host 排错，不放行 B–F 或真机。

补充核对：对 SHA-256 `35a17d2db0131a1c2a83f29a11722b69924ea70eae801ff69d343cecddded8a3` 的 FX30 6.01 av-cam.bin 逐字节校验，Kit 4K 变化位置（数据+指令）PAL 559、NTSC 425 个前像均匹配。Kit 独有数据变化分布在 184/108 个联合 span；span 不等于编码器行数。详见本地 verification.log。前像吻合不证明容量、用途或可录。
