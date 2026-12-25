# arte_drift.map 全图框选与 F3

2026-12-19，Windows x64 测试版。原地图 SHA-256 为 `2FF24DADFFCFD98CAD2535E3B1DAE2F03C9DAE29D5CEDA3DA0F3FCEAAACA3185`。仅打开临时副本，使用隔离的测试设置。保留本机「缓存静态墙面（试验）」关闭状态。没有编译地图、启动游戏、打包或发布。

## 实测条件

- main 分支 `8d95164a8c7c8f0520dab058332994400e5768eb` 加已有工作区改动。开始时无暂存，69 个已修改文件和 35 个未跟踪文件。见[开始时的状态](../../build_qa/selection-f3/baseline.log)和[相关文件的已有差异](../../build_qa/selection-f3/baseline.diff)。
- Ryzen 5 5600X、RTX 5070、MSVC 19.44、Qt 6.8.1、Release。F3 和渲染日志均显示 Vulkan 1.2，Qt 离屏 1342 × 736，3D 控件 671 × 368。带阴影纹理，开启抗锯齿、特殊纹理透明、动画，关闭实体名、直接呈现和静态墙面缓存。
- 测试用 QFile::copy 复制指定 MAP 到临时目录，只从源目录加载 WAD 和查找模型。4363 个固体、175 个点实体。四视图，固定相机位置 (−544, 192, 1348)，偏航 45° 到 75°，俯仰 −10°，视野 90°。测试前后检查草稿版本未变。
- 对照使用同一配置与输入序列。基线额外记录了方向指引绘制的计时，成品已去掉这两个计时字段。数据来自[优化前](../../build_qa/selection-f3/old.log)、[第一次](../../build_qa/selection-f3/new1.log)、[第二次](../../build_qa/selection-f3/new2.log)、[第三次](../../build_qa/selection-f3/new3.log)优化后测试。每轮独立启动。预试中不同缓存或标签配置的结果未混入。

## 实测数据

每格为中位数 / P95，单位毫秒，越小越好。中位数取中间两项均值，P95 取升序第 ⌈0.95 × 样本数⌉ 项。样本数指每轮有效操作数，8 次松手的 P95 等于这轮最大值。

| 操作 | 次数 | 优化前 | 优化后 1 | 优化后 2 | 优化后 3 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 框选松手到首次刷新 | 8 | 120.67 / 124.02 | 30.25 / 31.21 | 29.88 / 31.99 | 29.86 / 31.25 |
| 全选后 2D 中键平移 | 32 | 35.09 / 36.50 | 3.75 / 4.48 | 3.82 / 4.78 | 3.77 / 4.85 |
| 全选后 2D 滚轮缩放 | 32 | 38.86 / 43.10 | 10.08 / 12.23 | 9.78 / 13.31 | 9.63 / 12.64 |
| 全选后右键转动 3D，开 F3 | 48 | 20.28 / 23.47 | 17.14 / 21.70 | 16.18 / 18.17 | 15.71 / 17.84 |
| 全选四视图重画，开 F3 | 32 | 20.98 / 23.90 | 17.28 / 20.11 | 16.97 / 19.51 | 17.12 / 20.31 |
| 全选四视图重画，关 F3 | 32 | 21.21 / 22.18 | 17.09 / 19.61 | 16.93 / 17.99 | 17.44 / 23.12 |
| 空选四视图重画，开 F3 | 32 | 18.96 / 21.83 | 18.75 / 21.99 | 18.59 / 21.03 | 18.50 / 21.40 |
| 全选中心几何拾取，开 F3 | 32 | 0.086 / 0.152 | 0.101 / 0.266 | 0.089 / 0.228 | 0.097 / 0.241 |

- `release` 丢弃第一次预热。松手事件本身中位数约 3 毫秒，表中加上一次 Qt 事件处理，测得首次反馈。初次先用红色线框，后台再补齐两像素轮廓，不包含等待精细轮廓的时间。`pan` 与 `zoom` 各做两组往返，按事件、顶视图重画和事件队列处理总时间统计，均在关闭 F3 时测量。
- `dragturn` 发送右键移动事件并重画相机，`turn` 固定姿态后强制四个视口重画，两者都处理事件队列、丢弃 5 次预热。首轮全选开 F3 时，三个 2D 视口合计中位数从 5.93 降到 3.02 毫秒，3D 视口从 14.74 降到 14.01 毫秒。F3 开关差异较小。仍有每帧几何上传与离屏回读。
- 拾取为独立计时的 `pickMapSurface`，纹理表为空。全选开 F3 的四轮各 32 次均命中 brush 1，拾取耗时有小幅增加，未测系统鼠标到显示器的端到端延迟。
- F3 面板在整段脚本中还采样等待、切换和反复框选间隔。基线最后一次面板 P50 / P95 为 20.27 / 109.59 毫秒，优化后三轮分别为 17.49 / 60.31、17.10 / 62.02、17.13 / 59.71 毫秒。仍有超过 100 毫秒的间隔，不能用这些数反推持续转动帧率。

## 复现

在项目根目录使用 VS 2022 x64 Native Tools 命令行构建，依赖位置沿用本机 QA 环境。

```bat
cmake -S . -B build_qa/selection-f3 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/selection-f3 --target gams_ui_tests gams -j 6
```

在项目根目录用 PowerShell 执行。真实地图仅用于显式启用的副本测量。常规回归使用已有合成网格副本。

```powershell
$qa="$PWD\build_qa\selection-f3"
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:GAMS_SELECTION_ROUTE="F:/Download/arte_drift/src/arte_drift.map"
$env:GAMS_VIEW_TRACE="1"
$env:GAMS_SELECTION_CACHE="0"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests --gtest_filter=BrushSelection.DISABLED_FullMapFrameTiming
$env:GAMS_BRUSH_GRID="$qa/grid_36608.map"
Copy-Item -LiteralPath "build_qa/brush_stress/grid_36608.map" -Destination $env:GAMS_BRUSH_GRID
Remove-Item Env:GAMS_VIEW_TRACE
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.StationaryMarquee*:EditorLayoutTest.SelectedFgdDoor*:EditorLayoutTest.EntityFacing*:EditorLayoutTest.SelectedLight*:EditorLayoutTest.Teleport*:EditorLayoutTest.GridCameraGuide*:BrushSelection.*:ComponentTransform.*:EditorLayoutTest.Vulkan*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.Grid*:EditorLayoutTest.PerformancePanel*:EditorLayoutTest.TexturedCamera*:EditorLayoutTest.FourViews*:EditorLayoutTest.ZoomAt*:EditorLayoutTest.OverlappingGrid*:EditorLayoutTest.SoundRange*:EditorLayoutTest.ModelSettingsDrawInGrid*:EditorLayoutTest.RestoreMode*:EditorLayoutTest.NavigationAndTools*:EditorLayoutTest.ChangingTools*:EditorLayoutTest.WindowMenuNavigates*:EditorLayoutTest.FirstViewAfterClosing*:EditorLayoutTest.ClassicAndIndependent*:EditorLayoutTest.KeyboardCycles*:VulkanFaceSelection.*:VulkanToolTransparency.*:VulkanMixedOverlap.*:VulkanReadback.*:VulkanFiltering.*:ViewPerformance.VulkanSelectionCoalesces*:ViewPerformance.Ridge*DragMoves*:ViewPerformance.RidgeStretch*:PointPicking.*:WalkEntities.*:BspWorkspace.VulkanStaticSelection*:BspTransfer.VulkanPreviewRenders*:EditorMaterials.*:Desktop.ReportPages*:Desktop.HistoryLarge*:Desktop.HistoryRefresh*"
& "$qa/gams_ui_tests.exe" --gtest_filter=WalkEntities.F5RelayOpens* --gtest_repeat=3
```

## 验证范围

合成回归在 2100 个固体和 1 个点实体上检查方向复用、清空后重选、缩放预览、精细轮廓回传及静止画面重复抓取一致性。见[修复前的失败记录](../../build_qa/selection-f3/marksRed.log)和[重点回归](../../build_qa/selection-f3/target.log)。旧 OpenGL 设置、Vulkan 渲染、纹理、选区和编译报告等包含在上述回归筛选中。

## 回归结果

- 重点回归 7/7 通过，副本计时基线 1 次、优化后 3 次均通过。两轮大范围回归各执行 217 项，通过 216 项，另有 7 项默认禁用。混合选择、实体朝向、Vulkan、旧 OpenGL 设置、F3 面板、纹理工具和编译报告与历史相关用例均通过。见[第一轮](../../build_qa/selection-f3/regression.log)和[第二轮](../../build_qa/selection-f3/recheck.log)。
- 两轮失败项均为 `WalkEntities.F5RelayOpensBothDoorsFromButtonOrTriggerWithoutBuild`。在 `tests/integration/walk_entities.cpp:3206` 等待 3500 毫秒后，角色横坐标仍未超过 24。新版[单独重复](../../build_qa/selection-f3/relay.log)通过 2/3，此前的 compiler-responsive 测试程序[单独重复](../../build_qa/selection-f3/relay-prior.log)通过 4/4。按相同顺序运行三个开门测试，[旧版](../../build_qa/selection-f3/priorSeq1.log)普通门超时，[新版](../../build_qa/selection-f3/afterSeq.log)中继门超时。两边的命令均为 `gams_ui_tests.exe --gtest_filter=WalkEntities.F5OpensWithEOrTouchAndWalksThroughWithoutBuild:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:WalkEntities.F5RelayOpensBothDoorsFromButtonOrTriggerWithoutBuild`。未修改 F5 行走逻辑和测试断言。

- 重新启动旧版测试程序并运行 `gams_ui_tests.exe --gtest_filter=WalkEntities.F5RelayOpens*`，[相同的中继门用例也在同一行超时](../../build_qa/selection-f3/priorCold1.log)，横坐标为 −20.03125，与新版两次回归一致。确认旧版可复现，不代表已定位或解决这项间歇性问题。

## 未验证项

截图未提供相机坐标。测试未重建全部外部 WAD、模型和天空搜索目录，末次面板约 3113 次绘制，截图为 4844 次。无法逐帧复现截图中的瞬时 19 FPS 或保证用户现场的最低帧率。没有以估算代替实测，也未验证所有相机位置、混合选区的逐像素前后等价性或全仓测试。按 [HINT 与 VIS 排查说明](hint-vis.md) 区分场景，本次为源 MAP 编辑器，PVS 计数不可用，未做 BSP 遮挡或 HINT 修改。

## 清理与保留

保留[本轮清理清单](../../build_qa/selection-f3/cleanup.csv)、测量日志、XML、源码、固定夹具和[当前测试程序（已清理）](refine-1224.md#archive-selection-f3)及其依赖。逐项核对路径、重解析点、长度和占用状态后，删除本轮合成网格副本、构建中间文件与临时缓存共 462 个文件，按删除后核对的文件长度合计 551,731,649 字节（526.17 MiB），无清单残留。真实 MAP 哈希复核一致，静态墙面缓存仍为关闭。
