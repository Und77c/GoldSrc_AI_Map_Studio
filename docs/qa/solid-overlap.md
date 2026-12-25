# 普通纹理直墙与斜墙重合时的 Vulkan 视口测试

2026-12-19。起点为 `8d95164` 和当前工作区，67 个文件已有修改，29 个未跟踪项，无暂存差异。保留上轮[特殊透明纹理测试](texture-overlap.md)的测试版和样图。本轮仅用合成 MAP 和仓库测试数据，未操作真实地图、运行游戏、编译 BSP 或发布。

## 测试设计

[生成器](../../tools/performance/texture_overlap.py)在 `--solid` 模式下生成 [Valve 220 测试图](../../build_qa/solid-overlap/sample/overlap.map)和[同目录 WAD](../../build_qa/solid-overlap/sample/overlap.wad)。12,000 个方块加上两排各 48 块的板，共 12,096 个固体。第一排前表面 X=160，第二排前表面 X=160+Z/2。每块板沿 Y 和 Z 各错开 2 单位，厚度递增，交替使用蓝灰 PANEL 和红色 BRICK。整个合成固体一起剪切形成斜面，避免在单个凸固体中引入重复面。

教程依据来自 catalog 的 errors 条目，按 reading 的 URL 及哈希核对[本机 ZHLT 原文](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html)，SHA-256 为 `fdf33515598788fda29073afe822c39c3f3a6ca882b71939e8d10cb01a2289f1`。其中 Brush with coplanar faces 指同一个固体内的共面错误。本次实测为不同固体的表面重合。源 MAP 视图没有 BSP 的 PVS，因此[HINT 与 VIS 检查](hint-vis.md)里的编译后可见集分析不适用。

## 原因和改动

- GPU 用深度选择可见面。两个面在几何上共面，但三角形形状、投影及插值舍入不同。转头时，两种纹理会轮流通过深度测试。重合的板还会反复覆盖同一批像素。[基线记录](../../build_qa/solid-overlap/before.log)显示，直墙、斜墙在不同帧的红色探针数都在 0 到 81 之间变化。
- [显示副本](../../apps/desktop/coplanar_faces.h)用固体包围盒树筛选重叠对象。对同向共面的多边形，依据较早固体的其他平面逐次裁掉公共区域，保留外侧片段、原始纹理轴和固体号。只允许已加载且遮罩无孔的纹理遮挡其他面。不同透明类别不互裁。原稿、碰撞和保存内容不变。
- [Vulkan 缓存](../../apps/desktop/walk_gpu.cpp)复用裁剪结果。改变视角和点实体不会重新裁剪。几何、贴图表、遮罩、透明选项或隐藏分组改变时重新判断。切换文档清除缓存。优先用邻近的前一块板裁剪，减少碎片。缓存模式的 48 个计时样本均无新增几何上传。
- [点选](../../apps/desktop/editor_render.cpp)先沿鼠标射线筛选候选固体，相同深度按文档顺序保留首个可见像素。轴对齐平面要求距离相等，斜面还允许相同法向下单精度点积的舍入误差，距离容差最多 0.001 单位。首次仅按距离精确相等时[斜面错选 48 次](../../build_qa/solid-overlap/first.log)。后续小场景还复现了透明工具斜面按中心排序造成的[两次错选](../../build_qa/solid-overlap/check.log)，现已让表面点选直接按源顺序判断。
- 对每个固体，包围盒相交数超过 256（含自身）时不依据不完整的邻居集合裁剪。单面裁剪若产生超过 64 块，则保留该面。这限制密集区域的预处理开销，也避免树的遍历顺序改变可见结果。

## 大地图实测

Windows x64，Ryzen 5 5600X，RTX 5070，Vulkan 1.2，Qt 6.8.1 Widgets，C++20，MSVC 19.44，CMake Ninja Release，GoogleTest 1.15.2。视口 1342 × 736，明暗纹理，开启过滤。相机分别位于 Y=0 与 Y=1152 附近，朝 +X，从 −6° 到 +6° 往返，俯仰为偏航的一半，横移为偏航数值的两倍。每组预热 6 帧再测 48 帧，含两轮往返。单层对照只在内存里移除斜墙后 47 块。逐帧测同步离屏渲染含读回和单独的中心表面点选。毫秒，中位数取第 24、25 项均值，P95 取第 46 项。

| 场景 | 帧中位数 前 → 后 | 帧 P95 前 → 后 | 点选中位数 前 → 后 | 点选 P95 前 → 后 | 串色点 前 → 后 | 错选帧 前 → 后 |
|---|---:|---:|---:|---:|---:|---:|
| 单层斜墙对照 | 0.98 → 1.01 | 1.19 → 1.33 | 4.39 → 0.12 | 5.38 → 0.15 | 0 → 0 | 0 → 0 |
| 48 层直墙，静态缓存 | 1.62 → 0.88 | 2.42 → 1.05 | 4.55 → 0.13 | 5.54 → 0.17 | 2118 → 0 | 32 → 0 |
| 48 层斜墙，静态缓存 | 1.71 → 0.98 | 1.85 → 1.16 | 4.45 → 0.12 | 5.30 → 0.15 | 1916 → 0 | 48 → 0 |
| 48 层斜墙，逐帧提交 | 7.11 → 6.44 | 9.51 → 6.87 | 5.13 → 0.15 | 7.00 → 0.26 | 1972 → 0 | 48 → 0 |

[最终记录](../../build_qa/solid-overlap/final.log)及[复测一](../../build_qa/solid-overlap/repeat1.log)、[复测二](../../build_qa/solid-overlap/repeat2.log)的三轮中，静态缓存直墙 P95 为 1.05–1.16 ms，斜墙为 1.16–1.23 ms。每组每轮共 3,888 个颜色探针和 48 次中心点选，全部通过。串色按应显示蓝灰的区域中红分量大于蓝分量计数，不能发现两块同色板互换，中心点另核对具体固体号。

单层对照没有渲染收益。逐帧提交的斜墙 P95 最差一次为 10.06 ms，未验证慢帧稳定改善。冷启动包括设备和管线创建、裁剪与首次上传，首次直墙从 187 ms 增到 198 ms，斜墙从 181 ms 增到 182 ms，不能据单次启动分离裁剪成本。以上不含系统输入和窗口呈现，未验证真实地图或其他显卡。未覆盖几何拖动预览、面编辑、光照、动态透明实体、天空、动画纹理和超过防护上限的密集相交区域。普通纹理的修复用于 MAP 纹理与明暗纹理视图，不改变 F5 或 BSP 的绘制策略。

## 复测命令

在项目根目录的 VS 2022 x64 开发环境里运行。使用新的样图目录，若已有样图则跳过生成。

```powershell
$qa = "$PWD/build_qa/solid-overlap"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 8
python tools/performance/texture_overlap.py "$qa/sample" --solid
$env:GAMS_SOLID_OVERLAP_MAP = "$qa/sample/overlap.map"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanCoplanar.*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=VulkanToolTransparency.*:VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:VulkanPreview.Appending*:VulkanPreview.TransientBrush*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.ClassicCommandBarChanges*:EditorLayoutTest.MapToolPictograms*:CommandBarGeometry.*:SurfaceProperties.SelectedFaceBlends*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanStaticSelection*:BspTransfer.VulkanTextureToggle*:BspTransfer.VulkanPreviewRenders*:ViewPerformance.*Sprite*:ViewPerformance.*Marker*:VulkanWalls.*:*SurfacePick*:*PickSurface*:EditorMaterials.WideAndThin*:VulkanCoplanar.*:VulkanPreview.*:ViewPerformance.VulkanLocalBrush*:ViewPerformance.VulkanPatch*:ViewPerformance.LargeStaticCache*:ViewPerformance.VulkanSelectionCoalesces*"
```

## 回归结果

[专项三项](../../build_qa/solid-overlap/final.xml)连续三轮通过。检查项包括转头、隐藏和恢复、透明孔、删除前板、普通与特殊透明纹理斜面，以及相距 0.125 单位的两层保持独立。[上轮精灵和透明板的合成路线](../../build_qa/solid-overlap/old-map.log)也通过。首次合并测试时有一项 8,200 个同位置固体的缓存测试因裁剪后不足 16 MiB 而跳过。限制过密区域的裁剪后，最终两轮均正常运行并通过。

[最终回归](../../build_qa/solid-overlap/final-regression.log)和[整组重跑](../../build_qa/solid-overlap/retry.log)均为 183/184。旧 OpenGL 设置不改变 MAP 和 F5 的 Vulkan 渲染器，BSP 相关 Vulkan 回归通过。唯一失败为 `WalkEntities.F5RelayOpensBothDoorsFromButtonOrTriggerWithoutBuild`，在 [walk_entities.cpp 第 3206 行](../../tests/integration/walk_entities.cpp#L3206)等候 3.5 秒超时。[单独运行](../../build_qa/solid-overlap/relay.log)使用 `--gtest_repeat=3 --gtest_filter=WalkEntities.F5RelayOpensBothDoorsFromButtonOrTriggerWithoutBuild`，一次超时、两次通过。[此前旧版测试记录](tool-texture-transparency.md)已有同一问题。本轮未改门或漫游逻辑，该项未解决。

## 清理

保留[测试版（已清理）](refine-1224.md#archive-solid-overlap)、测试程序和依赖、样图、WAD、日志与测量结果。按[文件清单](../../build_qa/solid-overlap/cleanup.csv)核对实际路径及大小后移除 460 个编译中间文件和缓存，文件长度合计 539,854,175 字节（514.85 MiB）。清理后使用 QA 目录自带运行依赖[复核三项通过](../../build_qa/solid-overlap/clean.xml)。
