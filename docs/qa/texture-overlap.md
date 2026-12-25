# 视角移动时的重叠纹理与精灵

2026-12-19，Windows x64 本机合成测试。起点为 `8d95164` 加工作区已有的 61 个已修改文件、27 个未跟踪项，无暂存差异。没有加载或改写真图，没有编译 BSP、启动游戏、打包或发布。

## 录像与实测的区别

用户录像 `QQ20261219-211540.mp4` 里可见 HINT、AAATRIGGER、实体连线和 MAP 视口。约 28.91 秒时，面板显示帧时间 48.86 ms、CPU 渲染 48.12 ms、GPU 历史值 0.64 ms，读回 11,852,544 字节。GPU 历史值与当前帧并非同步采样。录像无法确认真实图有几层精确共面，也无法确定有哪些精灵参与绘制。

[HINT 与 VIS 排查](hint-vis.md)针对已编译 BSP。本例为源 MAP，未使用 BSP 的 PVS。合成图只借鉴了 [TWHL 的 HINT 说明](https://twhl.info/wiki/page/Tutorial:_Hint_Brushes)中一个面用 HINT、其余面用 SKIP 的做法。通过 catalog、reading 找到本机原文并核对 SHA-256 `70bc7f49e654451e040eda00e58705cc15875dd078e277a9e77a87a03922a70d`。以下原因来自渲染代码、合成对照和像素检查。

## 复现与修复

- [生成器](../../tools/performance/texture_overlap.py)输出约 2.4 MB 的 Valve 220 MAP、八种自制纹理的 WAD 和项目自带测试精灵。4,363 个固体包括背景墙、4,350 个方块和 12 块薄板。最前两块 HINT 和 AAATRIGGER 在 X=128 部分重合，中心沿 Y 错开 48 单位。后十块每隔 28 单位一块，轮用六种特殊纹理。175 个点实体含一个 X=500 的可见精灵。保留的[测试地图](../../build_qa/overlap/sample/overlap.map)与同目录 WAD、SPR 一起使用。
- [视口](../../apps/desktop/editor_render.cpp)原先在非大缓存或要求点选编号的视图遇到精灵时停止向 Vulkan 提交有序透明层。其余更近的面全在 CPU 逐像素过滤与混合。画面覆盖越大、层越多，CPU 花费越大。移开精灵时原版从每帧 0 次 Vulkan 叠加绘制恢复为 12 次，这是独立于闪烁的卡顿原因。现在通过[精灵实例](../../apps/desktop/walk_gpu.cpp)的两个空闲分量各传 16 位编号，[顶点](../../apps/desktop/brush_vulkan.vert)和[片元](../../apps/desktop/brush_vulkan.frag)着色器在可见像素写回编号，透明孔保留下层编号。仅精灵存在时也能[读回点选结果](../../apps/desktop/brush_vulkan.cpp)。混合场景读回量前后相同。
- 共面时，按面中心排序会随转头反转，不同三角形的深度舍入也会改变谁通过深度测试。[优化前](../../build_qa/overlap/before.log)和[仅统一排序深度](../../build_qa/overlap/trial.log)均有 4 次中心颜色检查失败。最终对同向、严格共面且切向边界为整数的轴对齐盒子，在投影前按原提交顺序扣除已覆盖的区域，保留原始 UV 和露出的边。遮罩有孔的面不充当遮挡物。每平面区域达到 128 个矩形后停止加入新遮挡物，以限制开销。不同深度正常叠加。
- [首次裁剪](../../build_qa/overlap/clip.log)后颜色稳定，但[追加点选断言](../../build_qa/overlap/edges.log)发现两次仍选到后一个面。表面点选现在使用相同规则，开启空间剔除时先用已有射线测试排除无关固体。[小场景测试](../../tests/integration/walk_gpu.cpp)覆盖左右转头、静态缓存开关、隐藏、孔洞和露出的四边。[精灵测试](../../tests/integration/view_performance.cpp)覆盖四字节编号、选中高亮和透孔。

## 实测

AMD Ryzen 5 5600X、RTX 5070、Vulkan 1.2，MSVC 19.44、C++20、Qt 6.8.1、GoogleTest 1.15.2、Ninja Release。1342 × 736，明暗纹理、纹理过滤、实体透明、特殊纹理透明和实体连线开启，未开静态大缓存。每组预热 6 帧，再以每帧 1° 在 ±6° 之间往返两轮，眼睛沿 Y 同步移动，48 个样本。计时覆盖一次同步离屏 renderMapGpu 含读回，单独测中心 pickMapSurface。单位为毫秒，中位数取中间两项均值，P95 取升序第 46 项。这里不含窗口消息、Qt 显示和实际鼠标等待。

| 同一路线 | 渲染中位数 前 → 后 | 渲染 P95 前 → 后 | 点选中位数 前 → 后 | 点选 P95 前 → 后 | Vulkan 叠加绘制次数 前 → 后 |
|---|---:|---:|---:|---:|---:|
| 仅一层在视野内，精灵可见 | 42.05 → 6.18 | 46.02 → 7.12 | 2.810 → 0.055 | 3.886 → 0.081 | 0 → 2 |
| 12 层，精灵移出屏幕 | 6.66 → 7.05 | 6.97 → 8.05 | 2.385 → 0.083 | 2.532 → 0.131 | 12 → 11 |
| 12 层，精灵可见，无编号图 | 411.62 → 5.70 | 438.56 → 6.04 | 2.944 → 0.071 | 3.313 → 0.093 | 0 → 12 |
| 12 层，精灵可见，有编号图 | 412.26 → 6.42 | 448.53 → 6.80 | 2.920 → 0.071 | 3.215 → 0.089 | 0 → 12 |

[基线](../../build_qa/overlap/before.log)与[最终同路线](../../build_qa/overlap/picks.log)均逐帧保存计时、绘制次数、字节数和中心颜色。最重组另两轮的渲染中位数 / P95 分别为 [6.67 / 7.41](../../build_qa/overlap/repeat1.log)、[6.28 / 6.72](../../build_qa/overlap/repeat2.log)。精灵移出屏幕的对照组原本已在 GPU 上，复测 P95 为 7.89、9.34 ms，未测到这一组的渲染收益，尾部耗时偏高。压测板故意铺满视野，不能把倍数套到录像里的地图。

## 复测命令

先在项目根目录的 VS 2022 x64 开发环境运行，使用新目录，已有样例可跳过生成。保留运行依赖与当前测试版，重建时需重新配置。

```powershell
$qa = "$PWD/build_qa/overlap"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 8
python tools/performance/texture_overlap.py "$qa/sample"
$env:GAMS_OVERLAP_MAP = "$qa/sample/overlap.map"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanToolTransparency.*:ViewPerformance.VulkanBatchedSpriteIds*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=VulkanToolTransparency.*:VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:VulkanPreview.Appending*:VulkanPreview.TransientBrush*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.ClassicCommandBarChanges*:EditorLayoutTest.MapToolPictograms*:CommandBarGeometry.*:SurfaceProperties.SelectedFaceBlends*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanStaticSelection*:BspTransfer.VulkanTextureToggle*:BspTransfer.VulkanPreviewRenders*:ViewPerformance.*Sprite*:ViewPerformance.*Marker*:VulkanWalls.*:*SurfacePick*:*PickSurface*:EditorMaterials.WideAndThin*"
```

[专项 10/10](../../build_qa/overlap/picks.xml)，含显式启用的长路线。[回归 171/171](../../build_qa/overlap/regression.xml)，与专项有交集。包括 MAP 与 F5 在旧 OpenGL 设置下使用 Vulkan、BSP 纹理与点选、透明合成、精灵和遮挡测试。初次变更函数参数后旧对象链接失败，重新编译调用方后链接通过。

未验证真实地图的帧率、实机输入到显示延迟、其他显卡。去重限于特殊纹理透明模式，未处理普通不透明纹理、斜面、非整数边界、仅近似重合、移动预览或光照预览中的深度冲突。不支持的半透明模型等仍可能触发软件合成。

## 清理与复核

保留报告和原始测量后，逐项校验路径和文件大小，按[清单](../../build_qa/overlap/cleanup.csv)清理本轮的 462 个编译中间文件和缓存。确认删除文件共 538,947,261 字节（513.98 MiB，按文件长度合计）。保留[主程序测试版（已清理）](refine-1224.md#archive-overlap)、测试地图和相邻的两项资源、测试程序、运行依赖及日志。清理后不用开发环境的 PATH 单独运行测试程序，首次缺少 Qt6Test.dll，从项目 .deps 补入 QA 目录后，[4 项复核均通过](../../build_qa/overlap/clean.xml)，包括大型路线。
