# WOC 2.9.9 — 独立 HUD 试装包

本目录保存实际修改的 WOC 源文件和测试，不接入正式发布流程。`standalone.mk`
在 `build/pinned/` 检出 `robertnisipeanu/idrive-apps` 的
`115018dc7125637cb7fa9edf005df454716afea9`，执行未改动的
`../fullview-patch.js`，核对 `component.json` 为 `2.9.8` 且 WOC 目录的
Git 树为 `b4e4bc91d44f83b4263ab5a71e44c723a62b745c`，才复制本目录的源码。
历史版本标签只用于原有回滚测试。其余源码、依赖、打包器均来自该基线。

在仓库根目录运行（Linux、GNU Make、Git、Node.js、C++14、Rust 1.90.0
及 Clippy；车机打包另需 Docker amd64）：

```sh
make -C native/waze-on-cluster test
make -C native/waze-on-cluster package
```

输出 `native/waze-on-cluster/build/out/waze-on-cluster@2.9.9.tgz` 和 SHA256。
这两个命令都不上传文件、不更新目录源。`build/` 是可重新生成的本地工作区；
若基线校验不符，请先检查固定提交及 FullView 脚本，不要跳过校验。

## HUD 配置

- `hud_extract`：代码默认 `0`，随包 `waze-on-cluster.conf` 为 `1`。
  开启时只处理 `hud` 输出（`0x323`），不改变是否显示 HUD、尺寸或偏移。
  关闭后恢复原有 `hud_round_corners` 和 `hud_black_background` 行为。
- `hud_feather_pct`：默认 `5`，范围 `1–33`。按输出纹理短边的百分比
  计算四边渐暗宽度，最少 4 像素。标准 `452×200` 输出默认宽度为 10 像素。

在缩小前依据色度及邻域变化保留导航色块。在色块间的短缺口和转角附近
保留原图中有反差的细节，不凭空补画路线。以采样亮度中位数估计背景，
按连通区域筛选亮字和暗字，保留宽笔画和交叉点；浅底暗字转为黑底亮字。
图像和覆盖率用相同权重缩小，补偿细线和文字损失后，将边缘平滑衰减至
全范围黑色 `Y=0, U=V=128`。处理只读原始帧，不影响仪表取帧。
这是像素判定，并不读取地图语义；不同配色、压缩噪声和低对比度可能造成误留或漏选。
