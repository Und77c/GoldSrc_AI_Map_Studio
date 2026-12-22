# 3D 连续点选与助手刷新 · 2026-12-21

[Windows x64 测试版](../../build_qa/smooth-1221/gams.exe) · [专项结果](../../build_qa/smooth-1221/focused.log) · [测量摘要与哈希](../../build_qa/smooth-1221/summary.json)

## 实测

[工作区基线](../../build_qa/smooth-1221/baseline.txt)为 56a1d5b 加 74 项未暂存改动和 43 项未跟踪文件，暂存为空。Windows x64，MSVC 19.44，Qt 6 Widgets，C++20，Ninja Release，GoogleTest，RTX 5070。先查 Git 状态与差异，使用独立目录[配置](../../build_qa/smooth-1221/config.log)并[构建](../../build_qa/smooth-1221/updated-build.log)。本机 Ninja 的 MSVC 头文件依赖记录缺失，已按[调用方清单](../../build_qa/smooth-1221/rebuilt.txt)强制重编其余引用新版 pickMapPoint 的目标文件。

合成 MAP 有 128 × 128 块地砖、一面墙、三盏灯。窗口 1240 × 800，Vulkan 纹理视口 320 × 252，缩放 1 倍，关闭直接呈现及限帧。视点沿 Y 在 0、64、128、192 间切换，X、Z、俯仰与偏航为 0，水平视角 73°。在重绘前向中心发送按下、松开，依次断言选中灯、挡住灯的墙、另一盏灯、空白。每版每种方式独立启动 3 次，每次预热 4 步、实测 96 步，每行每版 288 个样本。偶数中位数取中间两项均值，P95 取升序第 ⌈0.95 N⌉ 项。单位为毫秒。

| 操作 | 原中位数 | 新中位数 | 原 P95 | 新 P95 |
|---|---:|---:|---:|---:|
| 每步处理 Qt 事件，鼠标按下至松开处理完成 | 0.4684 | 0.1894 | 1.0830 | 0.8118 |
| 每步处理 Qt 事件，相邻两次重绘及事件处理完成的间隔 | 9.6199 | 5.8811 | 11.3020 | 7.9281 |
| 连续输入，鼠标按下至松开处理完成 | 3.5243 | 1.0576 | 4.9536 | 1.7451 |
| 连续输入，相邻两次同步重绘完成的间隔 | 6.5571 | 4.2521 | 8.7623 | 5.2932 |

第一组每步调用一次 QApplication::processEvents，间隔包含相机变化、点选、重绘与界面事件。第二组只同步重绘视口，下一次点击可能要先处理上次排队的助手刷新。两种方式分开比较，不能相加。两版全部命中序列符合断言，每轮计时后另取四个视点的 RGB32 图像，12 轮同一视点 SHA-256 全部一致。原始纳秒记录保留在[测试目录](../../build_qa/smooth-1221/)内，按 summary.json 的 run 名加 .log 读取。

## 定位与改动

- [初次复现](../../build_qa/smooth-1221/first.log)及基线均在测量后发现点实体列表失去共享。MapViewport 只读循环改用常量引用，避免 Qt 隐式分离。MapEditor::setSelection 清除预览后只为新选区刷新一次。
- [分段计时](../../build_qa/smooth-1221/probe.log)显示处理上一次助手刷新占据连续输入的大部分耗时。[助手细分](../../build_qa/smooth-1221/assistant-probe.log)的 assistant 行依次为对象编号和五段纳秒值，第三段从选区动作更新至选项刷新结束，末 96 条中位数 3.1588 毫秒。AssistantQuestions::refreshMapOptions 在按钮显隐变化时暂停网格布局，最后一次性通知布局更新。[只改布局的试测](../../build_qa/smooth-1221/grid-events.log)间隔中位数 6.3619 毫秒，列表共享断言当时仍未通过。临时计时探针已移除。
- MapViewport::pickPerspective 原本已对鼠标射线查询固体索引，pickMapPoint 仍逐个检查固体。现在对像素中心的射线另查同一索引，保留原始顺序。快照不同或边界退化时回到原路径。开启追踪后，末 96 条 r12pick 的像素判定中位数[改前](../../build_qa/smooth-1221/before-trace.log) 0.1529 毫秒、[改后](../../build_qa/smooth-1221/after-trace.log) 0.0159 毫秒。追踪与正式计时分开。

[13 项专项](../../build_qa/smooth-1221/focused.xml)全部通过，覆盖选区、助手按钮、移动后点选、遮挡与动画、拖动取消、分组以及旧 OpenGL 设置。3D、F5 和重新打开地图均记录 Vulkan。[双倍缩放](../../build_qa/smooth-1221/highdpi.log)3 项通过，Windows 对其中一次超出屏幕的窗口尺寸做了限制。[测试目录检查](../../build_qa/smooth-1221/modules.log)未找到文件名含 OpenGL 的模块。

## 复现

在项目根目录的 VS 2022 x64 开发者 PowerShell 使用新目录。优化前需要开始时的未提交快照并加入同一测速用例。测试自动创建和释放临时 MAP。

```powershell
$b='build_qa/smooth-1221-repeat'
New-Item -ItemType Directory "$b/tmp"
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_SCALE_FACTOR='1'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 5 --target gams_ui_tests gams
foreach ($mode in 'events','1') {
    $env:GAMS_DENSE_PICK_TIMING=$mode
    foreach ($i in 1..3) {
        & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanDensePicksKeepSceneSharedAcrossCameraMoves' *> "$b/$mode-$i.log"
    }
}
$env:GAMS_DENSE_PICK_TIMING=$null
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanDensePicksKeepSceneSharedAcrossCameraMoves:EditorLayoutTest.VulkanPickAfterPoseChangeRejectsPreviousMarker:EditorLayoutTest.VulkanWorldDragRetainsDashedPreviewAndCancels:EditorLayoutTest.OverlappingGridBrushesPickOutlinesAndCycleInViewDepthOrder:EditorLayoutTest.PurplePointCubeProjectsFacesAndPicksOnlyVisiblePixels:ViewPerformance.PointSamplingMatchesFullFrameAcrossAnimationAndOcclusion:MapAssistant.SelectionAction*:MapAssistant.LocalBrushSelectionSwitchesWithinWorldAndClearsOldFindings:BrushSelection.GridMarqueeToggleMenuGroupDragRotateAndUngroup:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
$env:QT_SCALE_FACTOR='2'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanDensePicksKeepSceneSharedAcrossCameraMoves:EditorLayoutTest.VulkanPickAfterPoseChangeRejectsPreviousMarker:MapAssistant.SelectionActionSwitchesBetweenExtensionBendAndEntityLink'
```

## 估算与未验证

由实测中位数计算，含 Qt 事件的操作间隔缩短约 39%。没有测鼠标硬件到屏幕显示的延迟、实际显示器帧间隔、持续漫游帧率、真实地图、其他设备或 x86。仅做专项，未运行全量回归、游戏、HLDS、打包或发布。

## 清理与交付核验

按[删除清单](../../build_qa/smooth-1221/cleanup.txt)逐项核实本轮独立目录路径和大小，清理 462 项中间文件、静态库和缓存，实测已删除文件合计 560,908,082 字节（534.92 MiB），不含编译中途重建的对象文件。保留测试版、运行依赖、测试工具、报告和原始日志。移除开发环境路径后第一次启动测试工具缺少 Qt6Test.dll，已从项目 .deps/bin 补到本轮目录。[再次独立运行点选专项](../../build_qa/smooth-1221/post-clean.log)通过，[gams.exe --smoke-test](../../build_qa/smooth-1221/smoke.log)退出码为 0。清理后临时目录无残留文件。
