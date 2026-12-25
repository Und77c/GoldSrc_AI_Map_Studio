# 局部选区的移动与拉伸

2026-12-19，基线为 `8d95164` 加工作区原有的 55 个已修改文件和 21 个未跟踪项，无暂存差异。只在新建的 `build_qa/solid-drag` 内构建 Windows x64 测试版。使用 MSVC 19.44、CMake Ninja Release、Qt 6.8.1 Widgets、GoogleTest 1.15.2。全部输入为合成数据。未打包，未动真实地图，未运行游戏或 HLDS。

## 复现与修复

- [修改前测试](../../build_qa/solid-drag/baseline.log)中，513 个固体选 512 个，右手柄从世界坐标 X = −32 拖到 0。松手前的白点在目标位置，松手后原位又出现白点，直到后台处理完毕。取消、提交两轮均复现。现在 `MapEditor::startSelectionEdit` 将拉伸比例和偏移保留到校验结束。`MapViewport` 和 `updateViews` 共用这次变换。移动量单独保留，避免给框内点实体附加拉伸偏移。
- 原来移动后未返回可用场景，局部拉伸还需逐个读写固体、重读整图。`BrushSelection::transformWorld` 用全图编号标出要修改的固体。`scaleMapBlock` 只改选中项，复用已校验的几何，未选项保留原文并共享面数据。条件包括单个 worldspawn、已解析的 Valve 220、全图至少 512 个固体。沿轴正比例拉伸使用同一纹理锁。检查场景顺序和摘要后才能复用，越界或闭合失败时不提交。
- 新版用 1,042 个固体中每三个选一个的非连续选区测试，覆盖八个分片和最后一个固体。开关纹理锁各测一次，与通用拉伸结果逐字节比较。检查未选面共享、越界拒绝、两次撤销。界面还检查手柄、重复绘制的底图生成次数、Esc 取消和撤销。见[专项结果](../../build_qa/solid-drag/verified.xml)。

## 4,096 个固体中选 2,048 个

隔一个选一个。每版先各热身一次，再交替执行 20 次平移 (16, 8, 0) 和 20 次沿 X 轴拉伸至 1.125 倍。每次从同一份源文档和几何缓存开始。计时从调用编辑函数开始，包含场景准备和缓存索引，不含窗口绘制、材料统计或显卡呈现。单位毫秒，P95 取从小到大第 19 个样本。

| 操作 | 原中位数 | 新中位数 | 原 P95 | 新 P95 |
| --- | ---: | ---: | ---: | ---: |
| 移动 | 7.92 | 6.30 | 8.38 | 6.88 |
| 拉伸 | 45.67 | 6.64 | 48.65 | 7.33 |

[初始工作区](../../build_qa/solid-drag/base-timing.log)和[最终版本](../../build_qa/solid-drag/verified-timing.log)中每种操作的 MAP 摘要均一致。日志中两列耗时分别为编辑和包含缓存准备的总耗时，单位纳秒。单看移动编辑函数，中位数从 5.10 增至 5.66 毫秒，原因是现在同步保留几何。收益来自后续场景准备少做一次计算。

## 105,880 个固体中选 460 个

对照为本轮已修正手柄回跳、分块拉伸仍要求选中至少 512 个固体的中间版。使用同一合成山体、窗口 1916 × 1040、顶视与相机各 658 × 372、网格 1、Vulkan、RTX 5070。用鼠标框选两块地形，右手柄水平拖动 24 像素。每版三次，列出原始值。样本有限，不推算持续帧率。

| 指标（毫秒） | [对照](../../build_qa/solid-drag/before-ridge.log) | [最终](../../build_qa/solid-drag/verified-ridge.log) |
| --- | --- | --- |
| 松手至提交完成 | 1274.73、1216.33、1230.00 | 555.47、547.75、609.81 |
| 提交期间最长界面定时器间隔 | 402.65、367.77、389.24 | 20.26、19.76、19.36 |

`transformWorld` 现在按全图固体数决定能否分块。符合条件的局部拉伸也在后台准备投影。每轮检查未选固体的边界、选区终点、遗漏数和撤销后的原文。三轮 MAP、顶视、前视、侧视和相机的最终摘要分别与对照一致。4 毫秒间隔的定时器仅反映界面响应，不能作为 GPU 帧间隔。

[中间复测](../../build_qa/solid-drag/after-ridge.log)还发现，按住手柄时再次抓取顶视图，曾在每轮触发一次超过 370 毫秒的绘制。鼠标移动原本先请求更新轮廓，随后又把整张底图标为过期。保留轮廓更新，复用位置和比例匹配的底图。最终同一操作中，三轮日志记录的顶视图单次绘制均不超过 11.38 毫秒。这个数字只适用于本次固定操作。

## 回归和限制

[25 项核心测试](../../build_qa/solid-drag/core.xml)和[57 项界面测试](../../build_qa/solid-drag/verified-reg.xml)通过。另行启用的计时用例和[10 万级全选连续移动、拉伸、移动、拉伸](../../build_qa/solid-drag/verified-chain.log)通过。连续输入检查逐次撤销和初始 MAP 原文。旧 OpenGL 设置下，[界面日志](../../build_qa/solid-drag/verified-reg.log)中的 MAP 三维和 F5 均使用 Vulkan。测试目录没有 OpenGL 模块。只测合成数据，未验证真实地图、x86、实际显示器延迟、BSP 浏览与便携包。原有移动和拉伸的坐标边界检查保持不变。

## 清理与交付

根据[本轮文件清单](../../build_qa/solid-drag/cleanup.csv)逐个核验并删除 486 个文件，包括合成网格、编译中间文件、缓存和冗余构建日志。按已删除文件长度合计 575,991,230 字节（549.31 MiB）。保留[测试版（已清理）](../qa/refine-1224.md#archive-solid-drag)、运行依赖、测试程序、[配置](../../build_qa/solid-drag/config.log)、[最终构建日志](../../build_qa/solid-drag/verified-build.log)和实验记录。上述本机文件位于 Git 忽略的测试目录。

## 复现命令

从项目根目录运行，先打开 MSVC 2022 x64 开发 PowerShell。仅在新目录中生成合成文件。重新测基线时，将测试代码放到本轮改动前的工作区副本，保持构建参数相同。

```powershell
$qa="$PWD/build_qa/solid-drag"
New-Item -ItemType Directory -Force $qa
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
$env:QT_FORCE_STDERR_LOGGING="1"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams gams_ui_tests -j 10
cmake --build $qa --target gams_tests -j 7
@'
from tools.performance.brush_stress import box
from pathlib import Path
with Path("build_qa/solid-drag/grid_4096.map").open("x",encoding="utf-8",newline="\n") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4096):
        f.write("\n".join(box(i))+"\n")
    f.write("}\n")
'@ | python -B -
$env:GAMS_BRUSH_GRID="$qa/grid_4096.map"
& "$qa/gams_tests.exe" "--gtest_filter=MapDocument.*:MapDraft.*:SelectedBrush.*"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=BrushSelection.DISABLED_PartialWorldTiming"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:ComponentTransform.*:EditorLayers.*:MapEditor.DraggingPointEntities*:MapEditor.PerspectiveDragsVisible*:MapEditor.SphereSegmentsAndSelection*:MapEditor.RepeatedGridClicks*:MapEditor.ShiftDragClones*:MapEditor.GroupShares*:MapEditor.StretchSnaps*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.GridSizeAndDisplay*:EditorLayoutTest.OverlappingGridBrushes*:EditorLayoutTest.VulkanMultiSelection*:EditorLayoutTest.VulkanWorld*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.ZoomAtExactGrid*:EditorLayoutTest.GridCameraGuide*:ViewPerformance.RidgeStretch*:ViewPerformance.RidgeDrag*"
$env:GAMS_RIDGE="rush"
$env:GAMS_RIDGE_COMMIT="move"
$env:GAMS_RIDGE_CHAIN="msms"
& "$qa/gams_ui_tests.exe" --gtest_filter=ViewPerformance.RidgeGestures
$env:GAMS_RIDGE_CHAIN=$null
$env:GAMS_RIDGE="rush-partial"
$env:GAMS_RIDGE_COMMIT="stretch"
$env:GAMS_LOAD_TRACE="1"
& "$qa/gams_ui_tests.exe" --gtest_filter=ViewPerformance.RidgeGestures --gtest_repeat=3
```
