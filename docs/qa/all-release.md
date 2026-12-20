# arte_drift · 全选后在 2D 平移并松手

## 比较方法

- [旧版](../../build_qa/mdl-release/gams.exe)为上一轮单模型松手优化后的测试版。[新版](../../build_qa/all-release/gams.exe)与旧版分别使用同目录的 UI 测试程序。以提交 `8d95164a8c7c8f0520dab058332994400e5768eb` 上的工作区为起点，[原有状态](../../build_qa/all-release/baseline.log)有 77 个修改、39 个未跟踪文件和 0 个暂存文件，保留[相关差异](../../build_qa/all-release/baseline.diff)。只构建测试版。
- Windows x64、MSVC 2022、Qt 6.8.1、C++20、Ninja Release。四视图窗口 1920×1040，顶视 649×368，网格 64，3D 671×368，渲染分辨率 1342×736，RTX 5070、Vulkan 1.2。相机位置 (-544,192,1348)，朝向 (45,-10)，视野 90°，模型距离 2000。隔离偏好中开启模型网格、顶点、十字线、抗锯齿、动画与拖动选区，隐藏实体名，关闭直接呈现和静态墙面缓存。
- 只读加载 `F:/Download/arte_drift/src/arte_drift.map`，使用同目录 WAD 和上级目录模型。临时副本包含 4363 个固体与 175 个点实体。第二组在副本中以 6×3 阵列增加 18 份 23 号模型，达到 193 个点实体。两组模型分别共 71750 和 148646 个三角形。后者为构造的压力场景，实际录屏中的摆放位置未复原。[MAP 和 MDL 摘要](../../build_qa/all-release/source.sha256)。
- 每种场景每个版本运行 5 次，奇数轮旧版先跑，偶数轮新版先跑。每轮先测单个模型并撤销，再缩小视图，框选并核对总数。从顶视中心水平拖动 16 步，在右侧 80 像素处松手。固定每组缩放，组间缩放有差异，只在同组比较新旧版。
- 单位为毫秒。全选松手从发送释放事件到异步编辑完成并再处理一轮 Qt 事件。拖动每步包含移动事件和一轮事件处理。单模型松手是同步提交加一轮事件处理。每格显示中位数 / P95。每组松手 5 次、移动 80 步，P95 分别为升序第 5、76 项。松手 P95 即本轮最大值。没有测显示器呈现时刻、F3 帧间隔或人工输入延迟。

## 实测结果

| 场景 | 旧版松手 | 新版松手 | 中位耗时降幅 | 旧版拖动每步 | 新版拖动每步 |
|---|---:|---:|---:|---:|---:|
| 175 点，全选 | 265.89 / 285.58 | 204.91 / 218.47 | 22.9% | 4.12 / 5.04 | 3.93 / 5.46 |
| 193 点，全选 | 343.55 / 353.83 | 205.73 / 217.53 | 40.1% | 4.00 / 4.75 | 4.02 / 4.74 |
| 175 点，单模型 | 41.89 / 42.69 | 41.36 / 42.23 | 1.3% | 2.47 / 3.24 | 2.44 / 3.34 |
| 193 点，单模型 | 51.44 / 52.20 | 50.68 / 51.57 | 1.5% | 2.47 / 3.07 | 2.42 / 3.04 |

全选时，193 点场景每次松手的中位耗时缩短约 138 毫秒，175 点场景缩短约 61 毫秒。拖动过程没有一致的加速，175 点时每步 P95 增加 0.42 毫秒。单模型差异很小。全选松手仍要约 0.2 秒，能感觉到停顿。

### 全选松手各阶段的中位数

| 场景 | 编辑 | 场景准备 | 发布 | 3D 绘制 | 三张 2D 绘制合计 |
|---|---:|---:|---:|---:|---:|
| 175 点，旧版 | 88.00 | 36.00 | 24.38 | 48.17 | 48.36 |
| 175 点，新版 | 68.00 | 39.00 | 24.55 | 48.26 | 约 5.56 至 8.42（范围） |
| 193 点，旧版 | 83.00 | 37.00 | 24.15 | 46.97 | 138.14 |
| 193 点，新版 | 70.00 | 39.00 | 25.46 | 48.27 | 9.67 |

视口仅记录至少 2 毫秒的绘制。175 点新版有视口低于阈值，按每个未记录视口 0 至 2 毫秒推算合计中位数范围。其他行都有三个记录。分项独立取中位数，部分工作并行，且有事件等待等开销，不宜直接相加。新版主要耗时在地图编辑、场景准备和 3D 绘制。

### 原始数据

- 175 点，旧版 [1](../../build_qa/all-release/baseOriginal.log)、[2](../../build_qa/all-release/baseOriginal2.log)、[3](../../build_qa/all-release/baseOriginal3.log)、[4](../../build_qa/all-release/baseOriginal4.log)、[5](../../build_qa/all-release/baseOriginal5.log)
- 175 点，新版 [1](../../build_qa/all-release/finalOriginal.log)、[2](../../build_qa/all-release/finalOriginal2.log)、[3](../../build_qa/all-release/finalOriginal3.log)、[4](../../build_qa/all-release/finalOriginal4.log)、[5](../../build_qa/all-release/finalOriginal5.log)
- 193 点，旧版 [1](../../build_qa/all-release/baseDense.log)、[2](../../build_qa/all-release/baseDense2.log)、[3](../../build_qa/all-release/baseDense3.log)、[4](../../build_qa/all-release/baseDense4.log)、[5](../../build_qa/all-release/baseDense5.log)
- 193 点，新版 [1](../../build_qa/all-release/finalDense.log)、[2](../../build_qa/all-release/finalDense2.log)、[3](../../build_qa/all-release/finalDense3.log)、[4](../../build_qa/all-release/finalDense4.log)、[5](../../build_qa/all-release/finalDense5.log)

## 改动与验证

1. 大选区平移时，`MapViewport::prepareModelWires` 在后台按可见网格、模型资源和移动后的变换准备透明线框，和地图提交同时进行。每个视图限 262144 个三角形、24 MiB 图像。选区、投影或模型不一致、图像未就绪时走原绘制流程。原图数量和加压组顶视图在最终记录中分别复用了 38 和 56 张模型图。
2. 混合平移至少 512 个固体时，`BrushSelection::transform` 汇总各线程已校验的片段，并计入固体和点坐标改写导致的长度差。整图解析仍检查结构、字节、摘要和节点预算。只有在实际固体边界且完整字节相同才会复用面与纹理信息。[片段测试](../../build_qa/all-release/parser.log)覆盖字节相同、纹理变化和截断。
3. 新版在计时结束后重新解析整图，对照 4363 个固体各自的边界和所有点实体位置，核对一次修订、撤销和重做的文件字节。合成混合场景使用 4096 个世界固体、64 个实体固体和 2048 个点实体。[初测](../../build_qa/all-release/wireTest.log)未命中预绘制，排查发现合成窗口的实体名按钮仍开启。改成在测试窗口直接关闭该按钮，[复测](../../build_qa/all-release/wireFixed.log)通过，保留命中断言。
4. [构建日志](../../build_qa/all-release/validatedBuild.log)及回归结果见下。仅覆盖指定的 MAP 编辑和相关测试。实体名开启、有过滤或图层、不同屏幕缩放时的收益未验证。未逐像素比较原地图画面，未测峰值内存、其他地图、全量测试或 BSP 游戏内可见性。未启动游戏、HLDS 或 GoldSrc 编译器。

- [MAP 核心](../../build_qa/all-release/mapCore.log) 52 项、[Windows UI](../../build_qa/all-release/regression.log) 98 项和[离屏剪贴板](../../build_qa/all-release/clip.log) 3 项全部通过，合计 153 项。已覆盖旧 OpenGL 偏好下的 Vulkan 主视口及 F5 漫游启动、混合框选、模型显示、取消和撤销重做。20 次单独启用的对照路线全部通过，未重复计入 153 项。
- 测试前后两个源文件的 SHA-256 均一致。只在项目内临时副本操作，保留本机设置。

## 复测命令

VS 2022 x64 开发者环境，仓库根目录。对照测试分别将 `GAMS_MDL_COPIES` 设为 18、0，旧版改用 `build_qa/mdl-release/gams_ui_tests.exe`。每次独立启动并保存日志。回归组使用新进程，不设置地图路线和跟踪变量。

```powershell
cmake -S . -B build_qa/all-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/all-release --target gams gams_ui_tests gams_tests -j 6
$qa="$PWD\build_qa\all-release"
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
$qa="$PWD\build_qa\all-release"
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

## 清理

按[本轮清单](../../build_qa/all-release/cleanup.csv)逐文件核对路径、链接、大小和占用，保留测试版、运行依赖、原始测量记录和源码。

已移除 504 个可重建文件，包括合成网格副本、编译中间产物和临时缓存，按已删除文件大小合计 591452220 字节（564.05 MiB）。没有残留测试地图。清理后将 PATH 限制在测试版与 Windows 系统目录，Qt 插件指向测试版目录，[重跑两项拖动测试](../../build_qa/all-release/local.log)均通过。

```powershell
$env:Path="$qa;$env:windir\System32;$env:windir"
$env:QT_PLUGIN_PATH=$qa
$env:QT_QPA_PLATFORM="windows"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.MixedMovePrepares*:EditorLayoutTest.ModelDragKeeps*"
```
