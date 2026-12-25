# 混合选区再次拖动与提交等待

2026-12-19，基线 `8d95164` 加开始时的 58 个已修改文件、25 个未跟踪项，无暂存差异。沿用[上轮混合场景](../qa/mixed-drag.md)。本轮在独立的 `build_qa/mixed-speed` 重新测量。Windows x64，MSVC 19.44，C++20，CMake Ninja Release，Qt 6.8.1 Widgets，GoogleTest 1.15.2。实测 Vulkan 与 NVIDIA GeForce RTX 5070，窗口 1440 × 900，顶视图 420 × 302，网格 16。

## 同条件实测

每档各 3 轮，以下为中位数，单位毫秒。每轮一次框选，从左侧固体起拖，提交后从右侧已移动的点实体再拖，最后从固体拖动并在松手时按 Esc。每次发送 8 条鼠标移动事件。首次移动和后 7 次合计均含 Qt 事件处理。松手时间从发送松手事件前计到检测到后台编辑结束，含轮询开销。

| 操作 | [常规优化前](../../build_qa/mixed-speed/before-regular.log) | [常规优化后](../../build_qa/mixed-speed/after-regular.log) | [大图优化前](../../build_qa/mixed-speed/before-large.log) | [大图优化后](../../build_qa/mixed-speed/after-large.log) |
| --- | ---: | ---: | ---: | ---: |
| 第一次拖动，首次移动 | 9.18 | 4.99 | 31.39 | 11.95 |
| 第一次松手至提交 | 100.46 | 58.92 | 685.49 | 243.45 |
| 第二次拖动，鼠标按下 | 0.19 | 0.23 | 1.05 | 1.08 |
| 第二次拖动，首次移动 | 117.21 | 38.16 | 397.84 | 82.98 |
| 第二次拖动，后 7 次移动合计 | 52.17 | 30.62 | 261.32 | 152.76 |
| 第二次松手至提交 | 109.88 | 58.19 | 582.10 | 242.95 |
| 第三次松手至取消完成 | 68.57 | 48.21 | 497.67 | 89.96 |

常规选中 4,096 个世界固体、64 个 `func_wall`、2,048 个点实体。大图选中 32,768 个世界固体、64 个 `func_wall`、8,192 个点实体。两档都额外保留框外两个固体和一个点实体。表内数据均开 `GAMS_LOAD_TRACE`，未开 `GAMS_VIEW_TRACE`。独立的[早期排查](../../build_qa/mixed-speed/inspect.log)与编译重叠，不计入对照。

## 改动与证据

- [BrushSelection::transform](../../apps/desktop/brush_selection.cpp) 先准备点坐标和固体实体。选中至少 512 个按场景顺序排列的世界固体时，尝试已有的 Valve 220 批量平移。经典格式和交错字段沿用通用写入。世界固体仍按面校验闭合和坐标范围。[joinMapBrushes](../../core/map_core/document.cpp) 按旧偏移改写世界实体之后的文本，再在新位置解析。全部成功才发布一次。大图每版 6 次有效移动，后台编辑耗时中位数从 484 降至 80.5 毫秒。场景准备约 66.5 毫秒，最终发布约 91 毫秒，仍需等待。
- [MapEditor::setSelection 和 MapViewport](../../apps/desktop/map_editor.cpp) 在选区变化时合并成员，供四视图复用。平移后复用名称的排版结果，仍按当前坐标重算标签位置和遮挡。宽度、字体或 DPI 变化会清除缓存。大图首轮每个二维窗口首次排版约 100 毫秒，第一次提交后的绘制中标签各约 3 毫秒。
- 点实体预览框按批次绘制。在二维视图关闭抗锯齿、使用不透明空心框时，仅绘制一次投影完全重合的框。没有合并地图中的实体。[大图跟踪](../../build_qa/mixed-speed/marker.log)和[常规跟踪](../../build_qa/mixed-speed/trace-regular.log)检查了重复拖动未增加顶视图名称排版数，顶视图预览框分别为 2,049 和 2,048 个。[中间版](../../build_qa/mixed-speed/mixed.log)仅用于定位，未单独测量各改动贡献。
- [界面测试](../../tests/integration/brush_selection.cpp) 逐个校验两次移动、框外对象、取消、撤销和重做。新增批量与单次写入的原文对照，覆盖两种纹理锁设置和越界点实体。新增[核心测试](../../tests/unit/map_document.cpp)检查变长坐标、后续字段偏移、越界替换和非法文本。

## 回归与限制

[核心测试](../../build_qa/mixed-speed/core.xml) 27 项通过。[界面回归](../../build_qa/mixed-speed/reg.xml) 61 项通过，默认禁用的计时用例未计入。[日志](../../build_qa/mixed-speed/reg.log)确认旧 OpenGL 配置下 MAP 三维和 F5 均使用 Vulkan。

混合拖动仍按次提交。未测上次提交前再次起拖、混合伸缩、实际显示延迟、真实地图、x86、BSP 或发布包。后 7 次移动中仍包含 Vulkan 更新的开销，不能从上述数据推算连续帧率。未运行游戏或 HLDS，未打包。

构建时 Ninja 没有正确识别本机 MSVC 中文头文件依赖。发现后停止了首次增量构建的测试启动脚本，按编译日志[列出的对象文件](../../build_qa/mixed-speed/rebuild.csv)重编受影响的 50 个编译单元，再运行界面测试。新增计数器初次编译时遇到 const 限定问题，已修正。[最终构建](../../build_qa/mixed-speed/marker-build.log)和[测试版程序（已清理）](../qa/refine-1224.md#archive-mixed-speed)保存在 Git 忽略目录。

## 清理

临时混合地图由 Qt 回收。按[清单](../../build_qa/mixed-speed/cleanup.csv)逐项删除并复核 486 个文件，含额外的合成网格、编译中间文件、缓存和冗余构建日志，按文件长度合计 580,899,363 字节（553.99 MiB）。重编中被替换的同名目标文件未重复计入。保留测试版、运行依赖、计时、测试日志和报告。

## 复现

在 MSVC 2022 x64 开发 PowerShell 使用[前轮构建命令](../qa/mixed-drag.md)，将独立新目录改为 `build_qa/mixed-speed-repeat`，并在构建目标中加上 `gams_tests`。优化前、后分别在包含当时工作区改动的两份源码上运行同一用例，设置相同的 Qt 路径和平台。以下用新目录示范复测。

```powershell
$qa="$PWD/build_qa/mixed-speed-repeat"
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
$env:QT_FORCE_STDERR_LOGGING="1"
$env:GAMS_LOAD_TRACE="1"
foreach ($tag in "large","regular") {
    $env:GAMS_MIXED_DRAG_LARGE=if ($tag -eq "large") {"1"} else {"0"}
    & "$qa/gams_ui_tests.exe" --gtest_filter=BrushSelection.DenseMixedMarquee* --gtest_repeat=3 "--gtest_output=xml:$qa/after-$tag.xml" *> "$qa/after-$tag.log"
    Select-String -Path "$qa/after-$tag.log" -Pattern 'mixed-ms|PASSED|FAILED'
}
$env:GAMS_VIEW_TRACE="1"
$env:GAMS_MIXED_DRAG_LARGE="1"
& "$qa/gams_ui_tests.exe" --gtest_filter=BrushSelection.DenseMixedMarquee*
$env:GAMS_VIEW_TRACE=$env:GAMS_MIXED_DRAG_LARGE=$env:GAMS_LOAD_TRACE=$null
& "$qa/gams_tests.exe" "--gtest_filter=MapDocument.*:MapDraft.*:SelectedBrush.*" "--gtest_output=xml:$qa/core.xml" *> "$qa/core.log"
@'
from tools.performance.brush_stress import box
from pathlib import Path
with Path("build_qa/mixed-speed-repeat/grid_4096.map").open("x",encoding="utf-8",newline="\n") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4096):
        f.write("\n".join(box(i))+"\n")
    f.write("}\n")
'@ | python -B -
$env:GAMS_BRUSH_GRID="$qa/grid_4096.map"
$filter="BrushSelection.*:ComponentTransform.*:EditorLayers.*:MapEditor.DraggingPointEntities*:MapEditor.PerspectiveDragsVisible*:MapEditor.SphereSegmentsAndSelection*:MapEditor.RepeatedGridClicks*:MapEditor.ShiftDragClones*:MapEditor.GroupShares*:MapEditor.StretchSnaps*:EditorLayoutTest.OrthographicEntityColorsAndNames:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.GridSizeAndDisplay*:EditorLayoutTest.OverlappingGridBrushes*:EditorLayoutTest.VulkanMultiSelection*:EditorLayoutTest.VulkanWorld*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.ZoomAtExactGrid*:EditorLayoutTest.GridCameraGuide*:ViewPerformance.RidgeStretch*:ViewPerformance.RidgeDrag*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$qa/reg.xml" *> "$qa/reg.log"
Get-Content "$qa/reg.log" -Tail 15
```
