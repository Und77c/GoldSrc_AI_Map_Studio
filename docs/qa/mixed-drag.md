# 大量实体与固体一起拖动

2026-12-19。在 `8d95164` 加已有工作区改动上测试，开始时有 58 个已修改文件、24 个未跟踪项，无暂存差异。本轮只改测试和文档。Windows x64，MSVC 19.44，Qt 6.8.1，CMake Ninja Release，GoogleTest 1.15.2，Vulkan，NVIDIA GeForce RTX 5070。窗口 1440 × 900，顶视图 420 × 302，网格 16。

## 场景与校验

[GoogleTest](../../tests/integration/brush_selection.cpp) 用临时 Valve 220 MAP 放置多层方块、64 个各含一个方块的 `func_wall` 和带独立名称、Z 坐标含 0.125 的 `info_target`、`light`。下表仅列选中的对象。框外另放 2 个世界固体和 1 个点实体。

| 档位 | 世界固体 | 固体实体 | 点实体 | 合计 |
| --- | ---: | ---: | ---: | ---: |
| [常规](../../build_qa/mixed-drag/regular.log) | 4,096 | 64 | 2,048 | 6,208 |
| [大图](../../build_qa/mixed-drag/large.log) | 32,768 | 64 | 8,192 | 41,024 |

顶视图一次框选，从左边的固体移动 (+96, +48, 0)。等提交后，从右边已移动的点实体拖动 (−96, +48, 0)。第三次从固体拖动，松手后立即按 Esc。每次发 8 个鼠标移动事件，确认预览期间草稿版本不变，每次有效松手只增加一个版本。逐个核对场景中固体的归属、索引和两端坐标，点实体的编号、类型、名称和位置。检查框外对象没有移动，取消后原文不变。连续撤销两次再重做两次，每一步都与对应 MAP 快照逐字节比较。

## 实测

最终版两档各重复 3 轮，全部通过。各列为 3 次的中位数，单位毫秒。首次移动和随后 7 次均包含 Qt 事件处理。松手到完成从发送松手事件前计至等待函数观察到后台编辑结束，含松手处理和轮询开销，取消行也含 Esc。它不代表最后一帧的显示时间。

| 档位和顺序 | 按下 | 首次移动 | 后 7 次合计 | 松手处理 | 松手到完成 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 常规，固体 | 0.26 | 9.06 | 26.69 | 0.04 | 118.95 |
| 常规，点实体 | 0.19 | 114.27 | 51.04 | 0.04 | 97.85 |
| 常规，固体后取消 | 0.21 | 114.30 | 30.27 | 0.04 | 65.16 |
| 大图，固体 | 1.39 | 30.66 | 90.87 | 0.04 | 654.92 |
| 大图，点实体 | 1.12 | 405.41 | 256.54 | 0.04 | 585.46 |
| 大图，固体后取消 | 1.26 | 397.04 | 203.18 | 0.04 | 422.43 |

大图第二、三次拖动的第一条移动事件均明显变慢。换回固体仍有这个现象。尚未单独定位绘制、事件队列和缓存更新各自的开销。初测的[常规](../../build_qa/mixed-drag/first.log)与[大图](../../build_qa/mixed-drag/first-large.log)只测按下到第八次移动的合计，分段计时版调整了采样间距，保证第一次移动越过系统起拖阈值，两个版本的数据分开保存。

[相关回归](../../build_qa/mixed-drag/reg.xml) 59 项通过，包含新增常规档。默认禁用的局部计时测试未计入。[日志](../../build_qa/mixed-drag/reg.log)核实旧 OpenGL 配置下 MAP 三维与 F5 均使用 Vulkan。[测试程序（已清理）](refine-1224.md#archive-mixed-drag)与[增量构建日志](../../build_qa/mixed-drag/large-build.log)保留在本地 Git 忽略目录。

未验证混合选区在上一次后台提交结束前抢接下一次拖动、混合伸缩、真实地图、x86、BSP 或发布包。无加速估算，未运行游戏或 HLDS，未打包。

## 清理

临时混合地图由 Qt 自动回收。按[清单](../../build_qa/mixed-drag/cleanup.csv)核对并清除合成网格、编译中间文件、缓存和冗余构建日志。本轮启动的 .NET 编译服务退出后，已重新核查其占用的 14 个文件。清单内 454 个文件全部清理，按文件长度合计 540,310,631 字节（515.28 MiB）。保留测试程序、运行依赖、报告、测试日志和计时数据。

## 复现

在项目根目录使用 MSVC 2022 x64 开发 PowerShell，使用空的独立构建目录。合成混合地图由测试创建和回收。额外的 4,096 方块文件供原有网格回归使用。

```powershell
$qa="$PWD/build_qa/mixed-drag-repeat"
New-Item -ItemType Directory $qa
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
$env:QT_FORCE_STDERR_LOGGING="1"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams gams_ui_tests -j 8
foreach ($tag in "large","regular") {
    $env:GAMS_MIXED_DRAG_LARGE=if ($tag -eq "large") {"1"} else {"0"}
    & "$qa/gams_ui_tests.exe" --gtest_filter=BrushSelection.DenseMixedMarquee* --gtest_repeat=3 "--gtest_output=xml:$qa/$tag.xml" *> "$qa/$tag.log"
    Get-Content "$qa/$tag.log" -Tail 6
}
$env:GAMS_MIXED_DRAG_LARGE=$null
@'
from tools.performance.brush_stress import box
from pathlib import Path
with Path("build_qa/mixed-drag-repeat/grid_4096.map").open("x",encoding="utf-8",newline="\n") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4096):
        f.write("\n".join(box(i))+"\n")
    f.write("}\n")
'@ | python -B -
$env:GAMS_BRUSH_GRID="$qa/grid_4096.map"
$filter="BrushSelection.*:ComponentTransform.*:EditorLayers.*:MapEditor.DraggingPointEntities*:MapEditor.PerspectiveDragsVisible*:MapEditor.SphereSegmentsAndSelection*:MapEditor.RepeatedGridClicks*:MapEditor.ShiftDragClones*:MapEditor.GroupShares*:MapEditor.StretchSnaps*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.GridSizeAndDisplay*:EditorLayoutTest.OverlappingGridBrushes*:EditorLayoutTest.VulkanMultiSelection*:EditorLayoutTest.VulkanWorld*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.ZoomAtExactGrid*:EditorLayoutTest.GridCameraGuide*:ViewPerformance.RidgeStretch*:ViewPerformance.RidgeDrag*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$qa/reg.xml" *> "$qa/reg.log"
Get-Content "$qa/reg.log" -Tail 15
```
