# arte_drift · 2D 拖动 MDL 后松手

## 测试条件和计时方法

- 以[上轮测试版（已清理）](refine-1224.md#archive-mdl-drag)作为起点，使用上轮同目录的测试程序重新测量基线。工作区提交 `8d95164a8c7c8f0520dab058332994400e5768eb`，[开工状态](../../build_qa/mdl-release/baseline.log)为 74 个已修改和 38 个未跟踪文件，无暂存。保留了[既有编辑器相关差异](../../build_qa/mdl-release/baseline.diff)。本轮测试版在[独立目录](../../build_qa/mdl-release/gams.exe)，未打包、发布或替换上轮程序。
- Windows x64、MSVC 2022、C++20、Qt 6.8.1、Ninja Release。四视图 1920×1040，顶视网格 649×368，步长 64，3D 视图 671×368，渲染 1342×736，RTX 5070、Vulkan 1.2。相机 (-544,192,1348)，方向参数 (45,-10)，视野 90°，模型距离 2000。开十字线、模型网格、抗锯齿、拖动选区、模型与纹理动画，直接呈现和静态墙面缓存关闭，使用隔离偏好。
- 在项目内临时副本读取 `F:/Download/arte_drift/src/arte_drift.map`，使用 src 内 WAD 和上级目录的模型。原始数量 4363 个固体、175 个点实体。另在 6×3 网格放置 18 份 23 号 `cycler_sprite`，共 193 个点实体。加载的 `drift.mdl` 有 4272 个网格三角形，两个场景的模型三角形合计分别为 71750 和 148646。后者是按录屏数量构造的压力场景，未推定用户实际的副本位置。[源文件摘要](../../build_qa/mdl-release/source.sha256)包含原 MAP 和 MDL。
- 最终对照中每种场景各启动新旧程序 5 次。每对试验连续执行，奇数轮旧版先跑、偶数轮新版先跑，减少不同时间段负载差异的影响。选中并居中 23 号实体后在顶视按下，发送 16 次移动，松手。每轮检查只有一次修订，撤销恢复原始字节。新版另在计时结束后对比独立重建的所有点位置，并检查固体列表仍共享。粘贴通过相同 MIME 数据在内存里放置，未动系统剪贴板。全选另缩小视图并核实选中数量。
- 表中均为毫秒，分别有 5 个松手样本、80 个移动样本。P95 取升序第 5、76 项。每组只有 5 次松手，P95 即该组最大值。松手包含鼠标释放和一轮 Qt 事件处理，事件处理本身只含同步派发，已计入总时间。全选含等待异步提交结束，粘贴为点击确认。各测量项均包含对应的编辑操作，无延迟提交。F3 计数、显示器实际呈现时间与手动输入延迟未单独测量。

## 实测结果

| 场景 | 优化前松手中位数 / P95 | 优化后松手中位数 / P95 | 中位耗时降幅 | 事件处理本身 | 拖动每步中位数 / P95 |
|---|---:|---:|---:|---:|---:|
| 原数量，175 点，单模型 | 144.63 / 150.11 | 43.35 / 43.96 | 70.0% | 62.13 → 16.26 | 2.52 / 3.28 → 2.66 / 3.48 |
| 增加 18 份，193 点，单模型 | 197.69 / 202.62 | 50.84 / 51.67 | 74.3% | 66.22 → 13.98 | 2.72 / 4.39 → 2.54 / 3.14 |
| 193 点，粘贴放置 | 204.45 / 212.84 | 155.61 / 160.60 | 23.9% | 70.28 → 67.91 | 2.38 / 4.01 → 2.34 / 3.77 |
| 4363 固体和 175 点全选 | 266.14 / 282.79 | 264.70 / 307.71 | 0.5% | — | 3.96 / 4.76 → 4.14 / 5.80 |
| 4363 固体和 193 点全选 | 363.83 / 382.99 | 375.39 / 406.52 | -3.2% | — | 4.17 / 5.23 → 4.16 / 5.12 |

### 单轮原始记录

- 175 点拖动和全选，优化前 [1](../../build_qa/mdl-release/baseOriginal.log)、[2](../../build_qa/mdl-release/baseOriginal2.log)、[3](../../build_qa/mdl-release/baseOriginal3.log)、[4](../../build_qa/mdl-release/baseOriginal4.log)、[5](../../build_qa/mdl-release/baseOriginal5.log)，优化后 [1](../../build_qa/mdl-release/finalOriginal.log)、[2](../../build_qa/mdl-release/finalOriginal2.log)、[3](../../build_qa/mdl-release/finalOriginal3.log)、[4](../../build_qa/mdl-release/finalOriginal4.log)、[5](../../build_qa/mdl-release/finalOriginal5.log)
- 193 点拖动和全选，优化前 [1](../../build_qa/mdl-release/baseDense.log)、[2](../../build_qa/mdl-release/baseDense2.log)、[3](../../build_qa/mdl-release/baseDense3.log)、[4](../../build_qa/mdl-release/baseDense4.log)、[5](../../build_qa/mdl-release/baseDense5.log)，优化后 [1](../../build_qa/mdl-release/finalDense.log)、[2](../../build_qa/mdl-release/finalDense2.log)、[3](../../build_qa/mdl-release/finalDense3.log)、[4](../../build_qa/mdl-release/finalDense4.log)、[5](../../build_qa/mdl-release/finalDense5.log)
- 193 点粘贴，优化前 [1](../../build_qa/mdl-release/basePaste.log)、[2](../../build_qa/mdl-release/basePaste2.log)、[3](../../build_qa/mdl-release/basePaste3.log)、[4](../../build_qa/mdl-release/basePaste4.log)、[5](../../build_qa/mdl-release/basePaste5.log)，优化后 [1](../../build_qa/mdl-release/finalPaste.log)、[2](../../build_qa/mdl-release/finalPaste2.log)、[3](../../build_qa/mdl-release/finalPaste3.log)、[4](../../build_qa/mdl-release/finalPaste4.log)、[5](../../build_qa/mdl-release/finalPaste5.log)

193 点的单模型松手中，事件派发中位数从 66.22 降至 13.98 毫秒，三个 2D 视图合计从 84.59 降至 17.65 毫秒，3D 视图从 36.63 降至 14.76 毫秒。各项分别取中位数，不能直接相加。新版写草稿约 2.99 毫秒，随后同步刷新约 10.94 毫秒。旧版在上一次测试记录为 186.04 毫秒，第一轮重测 184.50 毫秒，最终交替对照使用同一时段重新采集的 197.69 毫秒。

单模型松手仍需约 43～51 毫秒。175 点时拖动每步中位数增加 0.14 毫秒。混合全选没有稳定提升，193 点时提交中位数增加 11.56 毫秒，175 点时提交 P95 也偏高。全选涉及实际移动全部固体和模型，不满足单点复用条件。粘贴会新增实体，仍需要更新地图结构。没有对这些差异做统计显著性推断。

## 回归结果

[核心 51 项](../../build_qa/mdl-release/mapCore.xml)、[Windows 界面与 Vulkan 97 项](../../build_qa/mdl-release/finalRegression.xml)、[隔离剪贴板 3 项](../../build_qa/mdl-release/finalClip.xml)均通过。含旧 OpenGL 选项下继续使用 Vulkan、单模型及混合选取、缩放、精确坐标、撤销重做与另存副本。[3 个重点测试连续 6 轮通过](../../build_qa/mdl-release/directFinal.log)，重复次数未计入 151 项。最后修改了混合选择的新缓存使用条件并重跑全部 97 项界面和 3 项剪贴板回归。保留[首次编译](../../build_qa/mdl-release/initial.log)、[核心及测试构建](../../build_qa/mdl-release/finalBuild.log)、[界面测试构建](../../build_qa/mdl-release/verifiedBuild.log)和[最终链接](../../build_qa/mdl-release/mixedBuild.log)日志。

## 实现与检查

1. `MapDraft::apply` 写入单个 `origin` 时，`MapParser::parsePoint` 先核对前后字节及实体边界。只重新解析目标点实体，按长度差同步后续实体、键值、固体、面和纹理的位置，重新计算文件摘要。遇到未识别结构、其他区域变更或边界异常仍完整解析。新增测试对照从头解析、不同长度坐标、注释、后续面与纹理、撤销重做和异常输入。
2. `MapEditor::refresh` 仅在同步的同文档单点移动时更新可见点和模型点，保留原固体、投影、天空和纹理统计。仍更新模型、路径与连线，裁剪过滤、隔离或修订不一致时回到完整构建。属性刷新继续显示新坐标。普通坐标移动保留实体树和索引，自定义 FGD 将坐标用作关联字段时仍重新建立索引。
3. `MapViewport::drawGridModel` 在设备像素比为 1 且没有固体或混合选区时按需缓存大型模型的可见投影。每视口新增上限 16 MiB，小图上限仍为 8 MiB。视图大小、中心、比例、颜色和网格姿势都纳入失效判断。平移缩放期间或超出预算仍按原路径绘制。未测峰值显存及其他显示缩放比例。
4. [修复前合成回归](../../build_qa/mdl-release/red.log)确认松手会丢弃未变的实体标签。改动后检查坐标、底图、撤销、树节点及属性值。早期测试曾出现[额外绘制](../../build_qa/mdl-release/tree.log)，随后[4 次](../../build_qa/mdl-release/treeRepeat.log)和[10 次](../../build_qa/mdl-release/treeRetest.log)通过。单纯增加等待后另有[一次预览图没有变化](../../build_qa/mdl-release/direct.log)。最后让粘贴测试直接发送与计时路线相同的鼠标移动事件，避免依赖系统光标位置，保留图像变化和重画次数断言。实际桌面光标行为没有逐帧核验。
5. 本轮处理的是 MAP 视口编辑，未测试游戏内 BSP 可见集、HINT/VIS、F5 实际游玩、其他地图或完整项目测试套件。未启动游戏、HLDS 或外部 GoldSrc 编译器。

## 复测命令

在仓库根目录的 VS 2022 x64 开发者环境中运行。上轮基线把测试可执行文件换为 `build_qa/mdl-drag/gams_ui_tests.exe`，日志仍放入本轮目录。使用独立进程，分别指定 0、18 份副本。18 份副本另以 `GAMS_MDL_PLACEMENT=1` 测粘贴。额外的合成回归在新进程中运行，不设置路线变量。

```powershell
cmake -S . -B build_qa/mdl-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/mdl-release --target gams gams_ui_tests gams_tests -j 6
$qa="$PWD\build_qa\mdl-release"
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:GAMS_LOAD_TRACE="1"
$env:GAMS_VIEW_TRACE="1"
$env:GAMS_MDL_GRID_ROUTE="F:/Download/arte_drift/src/arte_drift.map"
$env:GAMS_MDL_COPIES="18"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests --gtest_filter=EditorLayoutTest.DISABLED_MdlGridMotion
```

```powershell
$qa="$PWD\build_qa\mdl-release"
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:GAMS_BRUSH_GRID="$qa/grid_36608.map"
if(!(Test-Path "$qa/grid_36608.map")){Copy-Item -LiteralPath "build_qa/brush_stress/grid_36608.map" -Destination "$qa/grid_36608.map"}
& "$qa/gams_tests.exe" "--gtest_filter=MapDocument.*:MapDraft.*:EntityIndex.*:DraftHistory.*:MapCopy.*:PointStamp.*:MapDiagnostics.*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.*Model*:EditorLayoutTest.*Mdl*:EditorLayoutTest.*Grid*:EditorLayoutTest.Preload*:EditorLayoutTest.Vulkan*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.SoundRange*:EditorLayoutTest.Teleport*:EditorLayoutTest.SelectedLight*:EditorLayoutTest.EntityFacing*:EditorLayoutTest.OverlappingGrid*:EditorLayoutTest.*FourViews*:MapEditor.DraggingPointEntities*:MapEditor.PerspectiveDragsVisible*:MapEditor.SelectedModel*:MapEditor.ShiftDrag*:MapEditor.SphereSegmentsAndSelection*:PointPicking.*:BrushSelection.*:VulkanFaceSelection.*:VulkanMixedOverlap.*:VulkanFiltering.*:VulkanToolTransparency.*:VulkanReadback.*:ViewPerformance.IncrementalEdits*:ViewPerformance.VulkanSelectionCoalesces*:EditorLayoutTest.*Origin*:EditorLayoutTest.*ObjectProperties*:MapEditor.RemovingMiddlePoint*:Desktop.ObjectPickerTracksActivePointDefinitions"
$env:QT_QPA_PLATFORM="offscreen"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushClipboard.MenuAndShortcuts*:BrushStamp.GridCommands*:SelectionMenu.CutAndPaste*"
```

## 附录 · 第一轮对照和调整依据

第一轮先连续跑基线，再编译并连续跑修改版。单模型明显改善，但混合全选 193 点的中位耗时从 343.93 增至 372.48 毫秒。日志中编辑、3D 和 2D 绘制都有波动，无法把差异全部归因于同一项。全选移动会使大量模型同时改变位置，随即失去旧投影，因此最终版在混合选择时跳过新的大型线框图像缓存，并交替复测。此表单独保留，不与最终结果合并。

| 场景 | 优化前松手中位数 / P95 | 优化后松手中位数 / P95 | 中位耗时降幅 | 事件处理本身 | 拖动每步中位数 / P95 |
|---|---:|---:|---:|---:|---:|
| 原数量，175 点，单模型 | 138.49 / 153.57 | 41.77 / 49.28 | 69.8% | 60.68 → 16.04 | 2.42 / 3.05 → 2.51 / 3.28 |
| 增加 18 份，193 点，单模型 | 184.50 / 186.97 | 51.03 / 56.68 | 72.3% | 60.62 → 13.65 | 2.36 / 2.91 → 2.62 / 3.44 |
| 193 点，粘贴放置 | 196.51 / 198.98 | 152.67 / 159.61 | 22.3% | 68.13 → 68.85 | 2.26 / 3.61 → 2.28 / 3.72 |
| 4363 固体和 175 点全选 | 254.32 / 275.69 | 265.09 / 285.54 | -4.2% | — | 3.82 / 4.42 → 4.12 / 4.82 |
| 4363 固体和 193 点全选 | 343.93 / 360.87 | 372.48 / 392.83 | -8.3% | — | 3.84 / 4.39 → 4.26 / 5.78 |

### 单轮原始记录

- 175 点拖动和全选，优化前 [1](../../build_qa/mdl-release/preOriginal.log)、[2](../../build_qa/mdl-release/preOriginal2.log)、[3](../../build_qa/mdl-release/preOriginal3.log)、[4](../../build_qa/mdl-release/preOriginal4.log)、[5](../../build_qa/mdl-release/preOriginal5.log)，优化后 [1](../../build_qa/mdl-release/postOriginal.log)、[2](../../build_qa/mdl-release/postOriginal2.log)、[3](../../build_qa/mdl-release/postOriginal3.log)、[4](../../build_qa/mdl-release/postOriginal4.log)、[5](../../build_qa/mdl-release/postOriginal5.log)
- 193 点拖动和全选，优化前 [1](../../build_qa/mdl-release/preDense.log)、[2](../../build_qa/mdl-release/preDense2.log)、[3](../../build_qa/mdl-release/preDense3.log)、[4](../../build_qa/mdl-release/preDense4.log)、[5](../../build_qa/mdl-release/preDense5.log)，优化后 [1](../../build_qa/mdl-release/postDense.log)、[2](../../build_qa/mdl-release/postDense2.log)、[3](../../build_qa/mdl-release/postDense3.log)、[4](../../build_qa/mdl-release/postDense4.log)、[5](../../build_qa/mdl-release/postDense5.log)
- 193 点粘贴，优化前 [1](../../build_qa/mdl-release/prePaste.log)、[2](../../build_qa/mdl-release/prePaste2.log)、[3](../../build_qa/mdl-release/prePaste3.log)、[4](../../build_qa/mdl-release/prePaste4.log)、[5](../../build_qa/mdl-release/prePaste5.log)，优化后 [1](../../build_qa/mdl-release/postPaste.log)、[2](../../build_qa/mdl-release/postPaste2.log)、[3](../../build_qa/mdl-release/postPaste3.log)、[4](../../build_qa/mdl-release/postPaste4.log)、[5](../../build_qa/mdl-release/postPaste5.log)

## 清理核验

核对[临时文件清单](../../build_qa/mdl-release/cleanup.csv)后删除 493 个本轮生成的临时文件，包括压测地图副本、对象文件和构建缓存。以已删除文件长度合计 587945976 字节（560.71 MiB）。保留本轮测试程序、依赖、日志、测量结果和报告。仅用测试版目录及 Windows 系统路径再次运行[3 项重点测试](../../build_qa/mdl-release/local.xml)，全部通过。原地图与 MDL 哈希未变，静态墙面缓存仍关闭。
