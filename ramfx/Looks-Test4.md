# FX30 6.01 Looks Test 4

Test 3 真机反馈为 Look Applied，切换 ST、VV 后用户仍未看到画面或名称变化。该提示只确认矩阵事务成功。Test 4 保留该事务，新增只读 Check Looks。发布版默认关闭。

## 机内操作

1. 在 RAMFX 的 Looks 选 Fujifilm，退出到原厂 Creative Look 列表，浏览 ST、VV，再退出。
2. 打开 RAMFX → System → Diagnostics，按一次 Check Looks，拍下前三行。无需 Start Trace。
3. 记录完成后，回到 Looks 选 Original。

第一行 Names 和 Help 是本次加载后，选择扩展滤镜期间，经过文本接口的原厂名称与帮助资源位图。低位到高位为 ST、PT、VV、VV2、FL、IN、SH。0 表示未命中该组资源，不能由此判断图像处理效果。

第三行 MDCUG 分别检查模式表、描述符、Chroma 索引、Chroma 槽、Gamma 候选区。+ 表示符合本机离线样本，X 表示内容不同，! 表示读取失败。右侧是第一个差异或读取失败的地址。全部通过仍不能证明候选空间独占、运行时选用该表或出片效果。

## 离线核对

参照 [Wildcard 切换顺序](../reference/wildcard/src/a6700_looks_pack_ram.c#L641) 和 [参数表](../reference/wildcard/src/a6700_fuji_spec.h)。FX30 原厂 CP 镜像里的 Gamma 描述符与静态、视频曲线分开校验。ST、VV 使用辅助描述符，SE 保留原厂 BW 曲线副本。BW 的 Acros 和 Mono HC 依赖 Gamma，Test 4 未启用这两项。FX30 采样的 Chroma 28、29 槽非空，离线模型保留两槽，使用 30 作为候选替代。矩阵索引不随 Chroma 改号。

以下命令使用本地原厂 CP 镜像和含 CP Chroma 页的采样目录。输出目录需为空。离线模型使用已知的原厂矩阵索引和空辅助槽，不能代替对相机实时状态的检查。

```bash
python3 ramfx/tools/looks601.py "$CP" "$CAPTURE"
RAMFX_LOOK_CHECK=1 RAMFX_STOCK_CP="$CP" RAMFX_CL_CAPTURE="$CAPTURE" \
  bash ramfx/build-r8-chunked.sh --diagnostics "$CAMERA_ROOT" "$OUT"
```
