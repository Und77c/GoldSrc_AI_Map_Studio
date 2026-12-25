# 混合重叠纹理与 4,096 个点实体的快速转头测试

2026-12-19，基线为 `8d95164` 加工作区已有的 67 个修改文件和 31 个未跟踪项，无暂存差异。仅测试合成源 MAP 和项目自带样例。未改写真图，未编译 BSP、启动游戏或打包发布。

## 样图与方法

[生成器](../../tools/performance/texture_overlap.py)使用 `--mixed` 生成[地图](../../build_qa/mixed-overlap/sample/overlap.map)、[纹理包](../../build_qa/mixed-overlap/sample/overlap.wad)和[测试精灵](../../build_qa/mixed-overlap/sample/sprites/beacon.spr)。三个文件要保留相对位置。样图含 12,026 个固体和 4,096 个点实体，分别为 2,048 个普通标记、1,024 个半透明标记和 1,024 个精灵。它们分布在两排墙的前后，不能将总数当作单帧可见数。

- 在 Y=0 的直墙组，AAATRIGGER 比 PANEL 先写入文件。在 Y=1800 的斜墙组，PANEL 在前，墙面方程为 X=384+Z/2。两组都留出一段露出的透明板。前方两侧各有五层不同深度的 HINT、BEVEL、ORIGIN、CLIP、SKIP，包含直面与斜面。后方为 BRICK 和 12,000 个方块。
- 教程依据为 catalog 的 sprite 主题，按 reading 的 URL 和 SHA-256 核对 [THE303 精灵教程](https://www.the303.org/tutorials/gold_sprite.htm)的本机原文 `9f583dc2d4be6721e6c5dfa804998645702059d3242ac1e56781777c6a4a7cae`。样图采用无名字的 env_sprite 和相对路径。实际加载数量由 [GoogleTest](../../tests/integration/walk_gpu.cpp) 检查。源 MAP 没有 BSP 的 PVS，不适用[编译后 HINT 与 VIS 排查](hint-vis.md)。
- Ryzen 5 5600X、RTX 5070、Vulkan 1.2、Windows x64，MSVC 19.44、Qt 6.8.1、C++20、Ninja Release、GoogleTest 1.15.2。1342 × 736 明暗纹理，开启过滤、特殊透明、实体透明与静态大缓存。有实体时带目标连线。每帧偏航改变 6°，在 ±18° 内来回，同时俯仰 ±6°、平移和推进精灵时间。预热 6 帧，再采 48 帧，含四次往返。
- 同步离屏 renderMapGpu 含读回与中心 pickMapSurface 分开计时。中位数取升序第 24、25 项均值，P95 取第 46 项。每帧中央 9 × 9 个探针应为蓝灰色，红分量高于蓝分量记为一次串色。另检查中心命中的是普通墙的固体编号。探针数并非整帧闪烁次数。

## 复现与修复

[基线](../../build_qa/mixed-overlap/before.log)的直墙中心 48 次都选到了工具面。原来两类面各自处理共面冲突，透明层和普通墙之间仍会因深度舍入互相覆盖。[显示副本](../../apps/desktop/coplanar_faces.h)现在按不透明面先写深度的顺序去掉重叠部分，不论固体先后。相同类别仍按文档顺序，保留透明板露出的边。开启遮罩时有透明孔的纹理不作为完整遮挡物。[表面点选](../../apps/desktop/editor_render.cpp)也先判断不透明面，再按源顺序检查透明面。

带点选编号的斜墙原来每帧 Vulkan 透明叠加绘制次数为 0，因为遇到半透明标记后，后续透明层都转回了 CPU。[标记顶点](../../apps/desktop/walk_gpu.cpp)现在携带两段 16 位的点选编号，[顶点着色器](../../apps/desktop/brush_vulkan.vert)恢复编号，[片元着色器](../../apps/desktop/brush_vulkan.frag)保留选中边框。同一个凸方块可见面的内部互不交叠，因此可共用一次背景复制。方向箭头仍单独绘制。混合视图中相邻、同高亮状态的不透明标记可以一起提交，保留独立编号。修复后斜墙每帧 Vulkan 叠加绘制 519–771 次，读回量仍为 11,852,544 字节。

## 实测结果

| 场景 | 单帧中位数 ms 前 → 后 | 帧 P95 ms 前 → 后 | 点选中位数 ms 前 → 后 | 点选 P95 ms 前 → 后 | 串色点 / 3,888 前 → 后 | 错选 / 48 前 → 后 |
|---|---:|---:|---:|---:|---:|---:|
| 斜墙，去掉点实体和连线 | 1.16 → 1.05 | 1.96 → 1.24 | 0.140 → 0.130 | 0.320 → 0.219 | 1678 → 0 | 0 → 0 |
| 斜墙，有实体，无编号图 | 9.25 → 7.12 | 10.41 → 7.73 | 0.251 → 0.226 | 0.307 → 0.370 | 1678 → 0 | 0 → 0 |
| 直墙，有实体及编号图 | 56.16 → 8.01 | 80.07 → 8.22 | 0.277 → 0.231 | 0.401 → 0.345 | 1853 → 0 | 48 → 0 |
| 斜墙，有实体及编号图 | 60.80 → 7.72 | 86.49 → 9.75 | 0.279 → 0.234 | 0.397 → 0.440 | 2462 → 0 | 0 → 0 |

[第一步修复](../../build_qa/mixed-overlap/first.log)后，带编号的直墙和斜墙中位数分别为 8.34、8.13 ms。进一步合并不透明标记后，[最终版](../../build_qa/mixed-overlap/batched.log)、[复测一](../../build_qa/mixed-overlap/repeat1.log)、[复测二](../../build_qa/mixed-overlap/repeat2.log)直墙 P95 在 8.22–8.29 ms，斜墙 P95 在 8.56–9.75 ms。三轮四组探针与中心点选都通过。斜墙点选 P95 有波动，未证实稳定改善。首帧含设备创建与上传，不计入移动中的耗时。

这是合成压力测试，未验证真实地图、实际输入到屏幕呈现的延迟或其他显卡。没有覆盖动态透明模型、光照预览、面编辑、网格叠加等所有组合。[共面裁剪](solid-overlap.md)的密度与碎片上限仍然适用。只要有实际深度差且不在斜面舍入容差内，透明面仍保留独立混合。

## 复测

在项目根目录使用 VS 2022 x64 开发环境，样图目录已存在时跳过生成。

```powershell
$qa = "$PWD/build_qa/mixed-overlap"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 8
python tools/performance/texture_overlap.py "$qa/sample" --mixed
$env:GAMS_MIXED_OVERLAP_MAP = "$qa/sample/overlap.map"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanMixedOverlap.*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=VulkanToolTransparency.*:VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:VulkanPreview.Appending*:VulkanPreview.TransientBrush*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.ClassicCommandBarChanges*:EditorLayoutTest.MapToolPictograms*:CommandBarGeometry.*:SurfaceProperties.SelectedFaceBlends*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanStaticSelection*:BspTransfer.VulkanTextureToggle*:BspTransfer.VulkanPreviewRenders*:ViewPerformance.*Sprite*:ViewPerformance.*Marker*:VulkanWalls.*:*SurfacePick*:*PickSurface*:EditorMaterials.WideAndThin*:VulkanCoplanar.*:VulkanPreview.*:ViewPerformance.VulkanLocalBrush*:ViewPerformance.VulkanPatch*:ViewPerformance.LargeStaticCache*:ViewPerformance.VulkanSelectionCoalesces*:VulkanMixedOverlap.*"
```

## 验收

混合专项每轮 [4/4](../../build_qa/mixed-overlap/batched.xml)，覆盖两种文件顺序、静态缓存开关、实体边框、独立点选编号及画面比对。另跑[普通斜面旧路线](../../build_qa/mixed-overlap/old-solid.log)和[透明精灵旧路线](../../build_qa/mixed-overlap/old-alpha.log)，各 3/3。[回归 187/187](../../build_qa/mixed-overlap/regression.log)，与专项有交集。包括旧 OpenGL 设置下继续使用 Vulkan、BSP 纹理与点选、F5 和标记绘制。此前间歇超时的 F5 开门测试本次通过，未改动漫游逻辑。

按[清单](../../build_qa/mixed-overlap/cleanup.csv)核对后删除本轮 460 个中间文件与缓存，文件长度合计 540,067,067 字节（515.05 MiB）。保留[测试版（已清理）](refine-1224.md#archive-mixed-overlap)、测试程序与依赖、样图及资源、测量日志。清理后不借助开发环境 PATH 再次运行[专项 4/4 通过](../../build_qa/mixed-overlap/clean.log)。
