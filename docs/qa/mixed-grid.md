# 框选平移与二维网格边界回归

2026-12-19 在 Windows x64、MSVC 2022、CMake Ninja、Qt 6 Widgets、GoogleTest 环境中验证。起点为 `8d95164`，当时无已暂存、未暂存或未跟踪的项目改动。仅在新建的 `build_qa/mixed-grid` 下编译 Release 测试版。测试使用合成数据，视频只用于比对操作。

## 实测

先补单固体混合框选和边界显示两项测试，在原代码上两项均失败。第一次拖动仅改变固体坐标，两个点实体仍在原位，三个二维视图都缺少边线。修复后两项通过。随后扩展测试，最终 4 项专项测试及含这 4 项在内的 46 项相关回归均通过。

| 项目 | 实测结果 |
| --- | --- |
| 1 个固体、2 个框内点实体和 2 个框外点实体 | 手动确认框选后移动 (16, 8, 0)。点实体由 (−24, 8, 16.125)、(64, −8, 24) 变为 (−8, 16, 16.125)、(80, 0, 24)。框外两点未动。拖动时目标位置有黄色标记，松手前 MAP 字节未变。 |
| 连续移动、撤销与重做 | 第二次从固体外的选中点实体开始拖动，固体与两个点一起移动 (−16, −16, 0)。逐次撤销再重做，逐字节匹配相应的 MAP 快照。 |
| 后台移动 | 512 个合成固体共用同一位置以触发后台处理，自动确认框选。验证全部固体坐标、点实体坐标、连续拖动、撤销及重做。 |
| 无效输入 | 选入越界目标、worldspawn 或不存在的点实体编号均被拒绝，文档字节和修订号未变。 |
| 网格边界 | XY、XZ、YZ 各验证工作区尺寸 80、112 和默认 262144。检查每个视图四个方向边线的像素位置。默认尺寸用居中的滚轮事件缩到全貌。 |
| 兼容性 | 相关回归含编号组、单点拖动、固体复制、吸附、密集网格与缩放。旧 OpenGL 配置下，MAP 三维视图、F5 与退出 F5 后均报告 Vulkan，设备为 NVIDIA GeForce RTX 5070。 |

## 复现

在项目根目录的 x64 MSVC 2022 开发者 PowerShell 中执行。第一轮只加入最初的两个测试，使用相同的专项过滤条件。

```powershell
$qa = "$PWD/build_qa/mixed-grid"
New-Item -ItemType Directory -Force $qa
$env:TEMP = $env:TMP = $qa
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 10
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.MixedMarquee*:BrushSelection.GridBoundary*" "--gtest_output=xml:$qa/focused.xml"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:ComponentTransform.*:EditorLayers.*:MapEditor.DraggingPointEntities*:MapEditor.PerspectiveDragsVisible*:MapEditor.SphereSegmentsAndSelection*:MapEditor.RepeatedGridClicks*:MapEditor.ShiftDragClones*:MapEditor.GroupShares*:MapEditor.StretchSnaps*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.GridSizeAndDisplay*:EditorLayoutTest.OverlappingGridBrushes*:EditorLayoutTest.VulkanMultiSelection*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.ZoomAtExactGrid*:EditorLayoutTest.GridCameraGuide*-BrushSelection.StressGridDragNudgeAndDuplicate" "--gtest_output=xml:$qa/regression.xml"
```

本机保留[修复前日志](../../build_qa/mixed-grid/before.log)、[首次复测](../../build_qa/mixed-grid/after.log)、[专项结果](../../build_qa/mixed-grid/focused.xml)、[回归日志](../../build_qa/mixed-grid/regression.log)与[回归结果](../../build_qa/mixed-grid/regression.xml)。测试版见 [gams.exe（已清理）](refine-1224.md#archive-mixed-grid)。

## 清理与复核

本轮按[清单](../../build_qa/mixed-grid/cleanup.csv)移除 401 个可重建的中间文件、缓存和冗余编译日志，合计 531,460,786 字节（506.84 MiB，按已删除文件长度统计）。保留当前测试版、测试程序、运行依赖、报告与引用的日志。清理后再次运行 4 项专项测试，[全部通过](../../build_qa/mixed-grid/postcleanup.xml)。

## 未验证

未使用用户的原地图或第三方地图。未运行外部大地图压力样例、全量测试、x86、游戏、HLDS 或 BSP 浏览测试。未测性能收益。此次只改混合选区平移和工作区边界显示，未扩展混合旋转、缩放或复制。未打包或发布。
