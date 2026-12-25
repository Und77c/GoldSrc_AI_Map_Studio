# 选区连续拖动和松手后的等待

2026-12-19。基线为 `8d95164` 加工作区 57 个已修改文件、22 个未跟踪项，无暂存差异。包含[前一轮局部选区优化](SELECTION_PARTIAL.md)。使用 MSVC 19.44、CMake Ninja Release、Qt 6.8.1 Widgets、GoogleTest 1.15.2，Windows x64，Vulkan，NVIDIA GeForce RTX 5070。所有编译均在新建的 `build_qa/drag-queue`。仅测合成数据。

## 实测

[逐次数据](../../benchmarks/selection_terrain/queue.csv)来自相同种子生成的 105,880 固体山体图，初始 MAP 104,227,661 字节。窗口 1916 × 1040，顶视和相机各 658 × 372，网格 1。选择整图或左下角 460 个固体。四次操作依次为向右移动 18 像素、右手柄向左拉伸 13 像素，再重复一遍。单步实验向右拖动 24 像素。每种两轮，时间均以毫秒计。

| 操作 | 优化前 | 优化后 |
| --- | ---: | ---: |
| 全选连续四次，最后松手至提交，均值 | [3,143](../../build_qa/drag-queue/before-full.log) | [2,083](../../build_qa/drag-queue/verified-full.log) |
| 全选单次移动，松手至提交，均值 | [1,116](../../build_qa/drag-queue/before-move.log) | [1,008](../../build_qa/drag-queue/verified-move.log) |
| 全选单次拉伸，松手至提交，均值 | [1,132](../../build_qa/drag-queue/before-stretch.log) | [978](../../build_qa/drag-queue/verified-stretch.log) |
| 局选每次等提交后立刻再拖，提交完成到下次预览，中位数 | [1,330](../../build_qa/drag-queue/before-serial.log) | [17.65](../../build_qa/drag-queue/verified-serial.log) |
| 局选连续四次，前一次松手到下次预览，中位数 | [第二次按下未被接收](../../build_qa/drag-queue/before-partial.log) | [12.84](../../build_qa/drag-queue/verified-partial.log) |

- 局部连续四次从第一次按下到提交共 985 和 980 毫秒，最后松手后等待 940 和 938 毫秒。旧版只能逐次等待。相同的逐次等待方式下，总耗时均值从 6,322 降到 2,455 毫秒。其中最后一次松手至提交均值从 605 增至 642 毫秒，主要改善发生在重新开始拖动时。
- 连续输入的预览计时包含下次按下、移动与 Qt 处理绘制事件。逐步等待的预览计时还要扣除上次提交等待。每项六次衔接，按最近秩取 P95 即最大值。局部连续输入 P95 为 15.61 毫秒，逐步等待后的预览 P95 从 1,345.04 降至 23.52 毫秒。全选连续输入中位数从 4.73 降至 4.40 毫秒，P95 从 5.85 降至 5.50 毫秒。样本有限，不据此推算持续帧率或实际显示延迟。

## 实现与正确性

1. [原先的小样例](../../build_qa/drag-queue/before-unit.log)中，32,768 个固体选 128 个，后续操作被挡住。现在 `SelectionWatcher` 记录固定选区的下标，后续命中与轮廓只访问这些固体。背景保持静止，按新位置和尺寸继续操作。再次拖动时复用已有的线稿和高亮，避免三个窗口同步重画整图。
2. `MapEditor::startSelectionEdit` 在鼠标仍按住时可校验先前已释放的步骤。x64 同一选区最多四步共用一次画面更新。实测全选四步从两次发布变为一次。换选区、x86 仍最多三步。单份 MAP 超过 128 MiB 时逐步提交。额外保留一个待提交快照可能增加峰值内存，增量未测。
3. `MapParser::translateBlock` 分片内的小数缓存原先只收录最早的 4,096 个不同值。改成遇到冲突时用新值替换，每次复用都核对原值，保持 17 位有效数字。单步全选移动编辑阶段均值从 445 降至 329 毫秒，拉伸从 434 降至 334 毫秒。未单独测量各项改动的贡献。
4. [中间版](../../build_qa/drag-queue/after-partial.log)局选第二步起的 MAP 摘要与逐步等待不同。连续拖动时预估边界与面交点重算结果存在浮点差异。现在 `GridDrag` 记录鼠标位移、投影轴、手柄方向和吸附步长，按上一步已校验的边界重算。最终两轮全选、局选四步的每一步摘要均与各自对照相同。所有未选固体边界不变。单步全选移动、拉伸的 MAP 和四视图终点摘要也均与对照一致。

## 回归与限制

[26 项核心测试](../../build_qa/drag-queue/core.xml)和[58 项界面回归](../../build_qa/drag-queue/verified-reg.xml)全部通过。[旧 OpenGL 设置下的 MAP 三维与 F5](../../build_qa/drag-queue/verified-reg.log)均报告 Vulkan。默认禁用的局部计时用例不计入通过数。另测以下组合。

- [32,768 个固体选中 128 个](../../build_qa/drag-queue/verified-unit.log)，伸缩、移动交替四次并立即撤销末步，检查三次还原。初次复测的 [16.0000019 与 16](../../build_qa/drag-queue/after-unit.log)相差一个单精度浮点间隔。新增断言改用 GoogleTest 的浮点比较，同时独立核对逐步操作的 MAP 摘要。
- 山体局选[每次间隔 220 毫秒](../../build_qa/drag-queue/verified-delayed.log)、[五步跨批次](../../build_qa/drag-queue/verified-cross-batch.log)、[撤回第四步](../../build_qa/drag-queue/verified-undo.log)以及 [Esc 取消](../../build_qa/drag-queue/verified-cancel.log)通过。共有的前缀步骤摘要与逐步操作相同。
- 100,000 个合成方块分别测试[重新框选](../../build_qa/drag-queue/grid-retarget.log)、[越界后保留有效操作](../../build_qa/drag-queue/grid-invalid.log)、[校验中撤销](../../build_qa/drag-queue/grid-inflight.log)和[持续按住鼠标](../../build_qa/drag-queue/grid-hold.log)，均通过。
- 连续拖动适用于场景完整、无隐藏、无图层成员和区域限制的纯世界大图，选中至少 128 个固体。局部选区提交期间固定成员。未实测真实地图、混合实体连续编辑、长期内存占用、x86、BSP 浏览或发布包。未运行游戏和 HLDS，未打包。

[测试程序（已清理）](../qa/refine-1224.md#archive-drag-queue)及[构建日志](../../build_qa/drag-queue/verified-build.log)保存在本机，Git 忽略该目录。

## 清理

按[本轮清单](../../build_qa/drag-queue/cleanup.csv)逐个删除并复核 486 个文件，含两张合成网格、编译中间文件和冗余构建日志。按已删除文件长度合计 635,261,921 字节（605.83 MiB）。保留测试程序、依赖、计时数据及测试日志。

## 复现命令

从项目根目录运行，先打开 MSVC 2022 x64 开发 PowerShell。仅在新目录中生成合成文件。重新测基线时，将测试代码放到本轮改动前的工作区副本，保持构建参数相同。

```powershell
$qa="$PWD/build_qa/drag-queue"
New-Item -ItemType Directory -Force $qa
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
$env:QT_FORCE_STDERR_LOGGING="1"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams gams_ui_tests -j 8
cmake --build $qa --target gams_tests -j 8
@'
from tools.performance.brush_stress import box
from pathlib import Path
with Path("build_qa/drag-queue/grid_4096.map").open("x",encoding="utf-8",newline="\n") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4096):
        f.write("\n".join(box(i))+"\n")
    f.write("}\n")
'@ | python -B -
$env:GAMS_BRUSH_GRID="$qa/grid_4096.map"
& "$qa/gams_tests.exe" "--gtest_filter=MapDocument.*:MapDraft.*:SelectedBrush.*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:ComponentTransform.*:EditorLayers.*:MapEditor.DraggingPointEntities*:MapEditor.PerspectiveDragsVisible*:MapEditor.SphereSegmentsAndSelection*:MapEditor.RepeatedGridClicks*:MapEditor.ShiftDragClones*:MapEditor.GroupShares*:MapEditor.StretchSnaps*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.GridSizeAndDisplay*:EditorLayoutTest.OverlappingGridBrushes*:EditorLayoutTest.VulkanMultiSelection*:EditorLayoutTest.VulkanWorld*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.ZoomAtExactGrid*:EditorLayoutTest.GridCameraGuide*:ViewPerformance.RidgeStretch*:ViewPerformance.RidgeDrag*"
$env:GAMS_LOAD_TRACE='1'
function Invoke-RidgeCase([string]$tag,[string]$scenario,[string]$series,[string]$commit,[int]$repeats,[bool]$serial=$false){
  $env:GAMS_RIDGE=$scenario
  $env:GAMS_RIDGE_CHAIN=$series
  $env:GAMS_RIDGE_COMMIT=$commit
  if($serial){$env:GAMS_RIDGE_SERIAL="1"}else{$env:GAMS_RIDGE_SERIAL=$null}
  & "$qa/gams_ui_tests.exe" --gtest_filter=ViewPerformance.RidgeGestures "--gtest_repeat=$repeats" *> "$qa/$tag.log"
  rg 'ridge-chain ready|ridge-ms committed|ridge-chain wait|FAILED|selection edit_ms|selection publish|PASSED' "$qa/$tag.log"
}
& "$qa/gams_ui_tests.exe" --gtest_filter=BrushSelection.PartialWorldAccepts* *> "$qa/repeat-unit.log"
Get-Content "$qa/repeat-unit.log" -Tail 16
Invoke-RidgeCase repeat-partial rush-partial msms move 2
Invoke-RidgeCase repeat-full rush msms move 2
Invoke-RidgeCase repeat-serial rush-partial msms move 2 $true
Invoke-RidgeCase repeat-move rush "" move 2
Invoke-RidgeCase repeat-stretch rush "" stretch 2
$env:GAMS_RIDGE_DELAY=220
Invoke-RidgeCase repeat-delayed rush-partial msms move 1
$env:GAMS_RIDGE_DELAY=$null
Invoke-RidgeCase repeat-cross-batch rush-partial msmsm move 1
$env:GAMS_RIDGE_UNDO=1
Invoke-RidgeCase repeat-undo rush-partial msms move 1
$env:GAMS_RIDGE_UNDO=$null
Invoke-RidgeCase repeat-cancel rush-partial "" cancel 1
$env:GAMS_LOAD_TRACE=$env:GAMS_RIDGE=$env:GAMS_RIDGE_CHAIN=$env:GAMS_RIDGE_COMMIT=$null
@'
from tools.performance.brush_stress import box
from pathlib import Path
with Path("build_qa/drag-queue/grid_100000.map").open("x",encoding="utf-8",newline="\n") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(100000):
        f.write("\n".join(box(i))+"\n")
    f.write("}\n")
'@ | python -B -
$env:GAMS_BRUSH_GRID="$qa/grid_100000.map"
$env:GAMS_BRUSH_NAVIGATION=1
foreach($case in "retarget","invalid","inflight","hold") {
    $env:GAMS_BRUSH_RESUME=$case
    & "$qa/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGridDragNudgeAndDuplicate *> "$qa/repeat-grid-$case.log"
    Get-Content "$qa/repeat-grid-$case.log" -Tail 5
}
```
