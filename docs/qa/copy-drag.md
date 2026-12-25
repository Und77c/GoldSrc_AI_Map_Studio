# arte_drift.map 连续复制与拖动

2026-12-20。基线为 main 的 `8d95164a8c7c8f0520dab058332994400e5768eb` 加工作区已有改动，含上轮全选优化。开始时 69 个已修改文件、36 个未跟踪项，无暂存。保留[状态](../../build_qa/copy-drag/baseline.log)和[相关文件已有差异](../../build_qa/copy-drag/baseline.diff)。

## 录屏和复现范围

录屏 QQ20261220-01137.mp4 在约 12.48 秒显示已复制固体，场景有 13089 个固体、175 个点实体，选中 4363 个固体。约 22.48 秒状态栏显示正在移动，选中 13089 个固体，F3 显示当前帧 109.70 毫秒、历史最大值 422.88 毫秒。这些数字包含不同操作，不能直接和单次鼠标事件计时比较。

- Windows x64，MSVC 2022，Qt 6.8.1，CMake Ninja Release，GoogleTest。日志核实 RTX 5070、Vulkan 1.2、1342 × 736 离屏，四视图，3D 带阴影纹理，打开 F3、抗锯齿、动画、十字线和实体连线，隐藏实体名，网格 64。「缓存静态墙面（试验）」关闭。测试程序使用隔离设置。
- 每轮将指定源 MAP 复制到临时目录，仅改内存中的测试草稿。只从源目录加载 WAD 和查找模型。使用编辑器全图取景与自动选取的初始视点。以顶视图中心为起点，框选全图后 Shift 拖动 (−64, +8) 像素，在副本位置再 Shift 拖动 (+128, −16) 像素。重新全选，再普通拖动 (−64, +16) 及反向拖回。每次移动分 16 步，松手后等当前编辑完成。测试保存和恢复系统光标位置。
- 三轮前测与三轮后测均确认固体数量 4363 → 8726 → 13089，点实体数始终 175。拖动期间草稿版本不变，松手后每个操作只增加一个版本。未编译地图、启动游戏或改动真实地图。按 [HINT/VIS 排查说明](hint-vis.md)，本轮为源 MAP 编辑器，未涉及游戏内 BSP 潜在可见集。

## 实测

每格为中位数 / P95，单位毫秒，越小越好。每列合并三轮样本，中位数取中间值，P95 为升序第 ⌈0.95 × n⌉ 项。松手仅有 3 或 6 个样本，其 P95 等同最大值。

| 操作 | 每列样本 | 优化前 | 优化后 |
| --- | ---: | ---: | ---: |
| 按下鼠标及处理事件 | 12 | 1.11 / 1.40 | 1.15 / 3.55 |
| 第一次 Shift 复制，每步 | 48 | 9.86 / 21.47 | 4.22 / 5.27 |
| 第二次 Shift 复制，每步 | 48 | 70.77 / 77.01 | 4.28 / 5.32 |
| 全选 13089 个固体往返移动，每步 | 96 | 21.56 / 49.03 | 6.52 / 8.34 |
| 第一次复制松手至处理完刷新事件 | 3 | 604.86 / 611.58 | 337.81 / 345.70 |
| 第二次复制松手至处理完刷新事件 | 3 | 711.71 / 727.72 | 466.79 / 529.49 |
| 全选移动松手至处理完刷新事件 | 6 | 625.51 / 648.68 | 516.43 / 533.64 |
| 两次复制，松手后最久一次事件处理 | 6 | 254.92 / 288.21 | 106.12 / 160.83 |
| 全选移动，松手后最久一次事件处理 | 6 | 245.49 / 251.77 | 121.86 / 131.54 |

- `motion` 依次记录动作编号、步号、派发耗时、含一次 Qt 事件处理的总耗时、顶视图底图重建次数和方向计算累计次数。192 个移动样本中，顶视图底图重建由 192 次降至 0 次。移动时原位置箭头仍可用，十字线在底图上单独绘制，3D 动画按导航节奏暂缓，停下后自动恢复。
- `commit` 记录动作编号、松手事件耗时、观察到后台编辑完成的累计耗时、期间最长一次处理事件耗时、再处理一次刷新事件后的累计耗时、固体和点实体数。新版另记录后台准备的顶视图投影累计使用次数，每轮依次为 1、2、3、4。表中最后两行取每次操作中最长的事件处理时间，包含最后一次刷新。原始耗时字段均为纳秒。
- 移动松手到观察到编辑完成的中位数从 382.85 到 391.16 毫秒，后台额外准备三个 2D 投影，后续界面重画时间缩短。松手后仍可能出现百毫秒以上的主线程停顿。未测物理显示器呈现或手指到屏幕的完整延迟，未重建录屏中的全部资源搜索路径，未估算最低 FPS。
- 前测日志为[一](../../build_qa/copy-drag/before.log)、[二](../../build_qa/copy-drag/before2.log)、[三](../../build_qa/copy-drag/before3.log)。后测日志为[一](../../build_qa/copy-drag/after.log)、[二](../../build_qa/copy-drag/after2.log)、[三](../../build_qa/copy-drag/after3.log)。[原有全选路线复测](../../build_qa/copy-drag/originalRoute.log)中，4363 个固体全选、开启 F3 的四视图重画中位数 / P95 为 16.51 / 20.35 毫秒，中心几何拾取为 0.094 / 0.137 毫秒。

## 验证结果

- [修改前合成复现](../../build_qa/copy-drag/red.log)记录十字光标变化引起底图重建。修改后验证混合框选、副本数量和后台投影使用。新增 1366 个小实体、4098 个固体的测试，覆盖跨批次顺序、缓存复用、尾部越界拒绝和撤销。见[重点验证](../../build_qa/copy-drag/sceneTarget.log)。
- [Windows 回归](../../build_qa/copy-drag/regression.log)执行 236 项，232 通过、3 跳过、1 失败，另有 7 项默认禁用。3 个需要独立剪贴板的菜单、粘贴和撤销用例在 [Qt offscreen 环境](../../build_qa/copy-drag/offscreen.log)补测全部通过。合计 235/236。Shift 拖动复制与取消、36608 个固体网格、实体归属、纹理、Vulkan 和旧 OpenGL 选项相关检查通过。
- 剩余 `MapEditor.PerspectiveWireFollowsDragGripsAndAllShapeSettingsUntilEnter` 在 [map_editor.cpp](../../tests/integration/map_editor.cpp) 第 4143 行要求 12 个形状菜单项，实有 11 项。此前的线框检查通过，后续断言未执行。[上版同一用例](../../build_qa/copy-drag/priorWire.log)也在这里失败。保留原断言和菜单行为。本次未运行全仓测试或 F5 开门专项。

## 复现命令

项目根目录，在 VS 2022 x64 开发者命令行构建测试版。

```bat
cmake -S . -B build_qa/copy-drag -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/copy-drag --target gams_ui_tests gams -j 6
```

以下 PowerShell 命令在项目根目录运行。性能对比使用同一配置，复制路线每次启动单独的测试进程。真实 MAP 仅用于显式指定的副本测试。

```powershell
$qa="$PWD\build_qa\copy-drag"
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:GAMS_SELECTION_ROUTE="F:/Download/arte_drift/src/arte_drift.map"
$env:GAMS_VIEW_TRACE="1"
$env:GAMS_SELECTION_CACHE="0"
$env:GAMS_LOAD_TRACE="1"
$env:GAMS_COPY_DRAG_ROUTE="1"
foreach ($i in 1..3) {
    & "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests --gtest_filter=BrushSelection.DISABLED_FullMapFrameTiming *> "$qa/repeat$i.log"
}
Remove-Item Env:GAMS_COPY_DRAG_ROUTE,Env:GAMS_LOAD_TRACE
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests --gtest_filter=BrushSelection.DISABLED_FullMapFrameTiming
Remove-Item Env:GAMS_VIEW_TRACE,Env:GAMS_SELECTION_ROUTE,Env:GAMS_SELECTION_CACHE
$env:GAMS_BRUSH_GRID="$qa/grid_36608.map"
Copy-Item -LiteralPath build_qa/brush_stress/grid_36608.map -Destination $env:GAMS_BRUSH_GRID
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushClipboard.*:BrushStamp.*:SelectionMenu.*:MapEditor.ShiftDrag*:MapEditor.*Drag*:MapEditor.*Move*:ViewPerformance.IncrementalEdits*:BrushScene.*:MapEditor.*Selection*:MapEditor.*Paste*:MapEditor.*Clipboard*:EditorLayoutTest.SelectedFgdDoor*:EditorLayoutTest.EntityFacing*:EditorLayoutTest.SelectedLight*:EditorLayoutTest.Teleport*:EditorLayoutTest.GridCameraGuide*:BrushSelection.*:ComponentTransform.*:EditorLayoutTest.Vulkan*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.Grid*:EditorLayoutTest.PerformancePanel*:EditorLayoutTest.TexturedCamera*:EditorLayoutTest.FourViews*:EditorLayoutTest.ZoomAt*:EditorLayoutTest.OverlappingGrid*:EditorLayoutTest.SoundRange*:EditorLayoutTest.ModelSettingsDrawInGrid*:EditorLayoutTest.RestoreMode*:EditorLayoutTest.NavigationAndTools*:EditorLayoutTest.ChangingTools*:EditorLayoutTest.WindowMenuNavigates*:EditorLayoutTest.FirstViewAfterClosing*:EditorLayoutTest.ClassicAndIndependent*:EditorLayoutTest.KeyboardCycles*:VulkanFaceSelection.*:VulkanToolTransparency.*:VulkanMixedOverlap.*:VulkanReadback.*:VulkanFiltering.*:ViewPerformance.VulkanSelectionCoalesces*:ViewPerformance.Ridge*DragMoves*:ViewPerformance.RidgeStretch*:PointPicking.*:BspWorkspace.VulkanStaticSelection*:BspTransfer.VulkanPreviewRenders*:EditorMaterials.*:Desktop.ReportPages*:Desktop.HistoryLarge*:Desktop.HistoryRefresh*:WalkEntities.*-WalkEntities.F5*"
& "$qa/../selection-f3/gams_ui_tests.exe" --gtest_filter=MapEditor.PerspectiveWireFollows*
$env:QT_QPA_PLATFORM="offscreen"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushClipboard.MenuAndShortcuts*:BrushStamp.GridCommands*:SelectionMenu.CutAndPaste*"
```

## 清理与保留

保留[当前测试版（已清理）](refine-1224.md#archive-copy-drag)、运行依赖、测试源码、计时与回归日志、XML、[源文件校验值](../../build_qa/copy-drag/source.sha256)及[清理清单](../../build_qa/copy-drag/cleanup.csv)。逐项确认路径、链接、占用和长度后删除本轮合成网格副本、构建中间文件与临时缓存，按清单复核共删除 460 项、552,089,043 字节（526.51 MiB），清单无残留。源 MAP 的 SHA-256 前后一致，静态墙面缓存仍关闭。
