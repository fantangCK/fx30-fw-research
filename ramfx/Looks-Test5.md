# FX30 6.01 Looks Test 5

Test 4 真机返回 `Names 7F Help 0` 和 `MDCUG +++++ 00000000`。七项名称资源经过文字接口，五组采样符合预期。尚未验证名称实际显示、候选区独占性、录制或出片。

Test 5 在诊断构建中启用 Gamma、Chroma、矩阵及 Still/Movie 映射。保留 FX30 原有的 Chroma 28、29 槽，使用 30 作为第七个扩展槽。FL2/FL3 对应 IN、SH。Fujifilm 和 Leica 增加 BW 的 Acros 和 Mono HC。NT、SE 保留原效果。原厂图标不会随文本资源自动变化。

停止录制，先通过 System → Diagnostics → Check Looks 读取原状态。Stock 为原厂表，Matrix 为旧版矩阵，Full 为完整表。仅当表内容匹配已知组合才允许切换。菜单加载不会自动写入色彩表。

1. 选择 Original。固定曝光与白平衡，在原厂 VV 下拍一张彩色场景的 JPEG 作对照。
2. 选择 Fujifilm，重新选择 VV，拍相同场景。查看 Check Looks 是否为 Full Fujifilm。
3. 切回 Original，再次检查应为 Stock。记录失败提示时保留原状态，不要连续重试。

切换先逆序撤销上一套配置，再写入目标。每次写入前检查完整对齐窗口，写后读回，最终复核整套表。未知组合拒绝写入。回滚失败后禁止继续切换。内存写入仍有相机异常风险，不能用读回结果代替 JPEG 或视频对照。

## Still 对照记录

机身读回 Full Fujifilm，Names FF、Help 0，用户确认名称已变。DSC04337 和 DSC04338 的相机记录均为 Vivid、1/100 s、f/4、ISO 3200、21 mm，间隔 19 秒。按约定顺序推测前者 Original、后者 Fujifilm，文件本身没有确认扩展包的标记。自动白平衡的红、蓝增益分别下降约 0.34%、0.20%。

将 ARW 可见区从 (26,20) 裁至 6192×4128，RGGB 各减黑电平 512，按 48×48 对应 JPEG 分块。保留首张四通道均值均大于 80 且第二张每通道相对变化小于 2% 的 3606 块。在首张 JPEG 蓝减红大于 60 的 610 块中，第二张减第一张 RGB 均值差的逐通道中位数为 (+5.60,+5.31,−9.61)。近中性块取 RGB 极差小于 18，暗部均值低于 80，亮部高于 150。暗部 736 块绿通道变化中位数 +2.99，亮部 944 块 −5.28。

支持 JPEG 已发生系统性色调和颜色变化。尚无固定白平衡的回切对照，不能单独归因到某张表，也不能据此外推预览、BW 或视频。

## 构建和离线验证

沿用 [Test 4](Looks-Test4.md) 的本机数据源。默认发布包不启用新引擎。

```bash
RAMFX_LOOK_TONE=1 RAMFX_STOCK_CP="$CP" RAMFX_CL_CAPTURE="$CAPTURE" \
  bash ramfx/build-r8-chunked.sh --diagnostics "$CAMERA_ROOT" "$OUT"
tmp=$(mktemp -d)
python3 ramfx/tools/looks601.py "$CP" "$CAPTURE" --engine "$tmp/look-engine-data.h"
gcc -I"$tmp" -O2 -fsanitize=undefined,bounds -fno-sanitize-recover=all \
  ramfx/tools/test-look-engine.c -o "$tmp/test"
"$tmp/test"
```
