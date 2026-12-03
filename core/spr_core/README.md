# GoldSrc SPR 读取与预览

`spr::open` 以只读方式加载 IDSP v2。`spr::parse` 校验头、枚举、调色板、各帧矩形、分组结束时间和像素长度后，返回原始字节、SHA256、帧清单与公共坐标范围。尺寸上限为 8192×8192，文件上限 64 MiB，最多 8192 个槽位和 16384 个实际帧。索引图按当前帧生成。

**SPR Browser** 底部时间轴按文件顺序展开各槽位。普通帧使用作者选择的 fps，分组帧使用相邻累计结束时间之差。画布按帧原点对齐，同一动画可包含不同尺寸。界面显示调色板、方向、格式、尺寸、当前帧和分组信息。Normal 使用原始色表，Additive 在棋盘底图上加色，Index Alpha 以索引表示透明度并取第 255 项的 RGB，Alpha Test 将索引 255 设为透明。勾选 **Raw palette** 可直接比较原色。

[样例与 SDK 输入生成器](../../tests/fixtures/spr/make_samples.py) 仅在新目录写入原创动画、BMP 和 QC。[专项测试](../../tests/unit/assets_spr.cpp) 包含分组时间、损坏边界与 SDK 独立样本。
