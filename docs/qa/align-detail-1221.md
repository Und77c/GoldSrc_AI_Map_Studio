# 顶点对齐移动的完整轮廓和确认耗时 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-align-detail-1221) · [分次实测数据](../../build_qa/align-detail-1221/comparison.csv) · [各阶段输入和重绘](../../build_qa/align-detail-1221/summary.csv) · [原始 CSV、截图和构建日志](../../build_qa/align-detail-1221/)

## 实测

在 Ryzen 5 5600X、RTX 5070、Windows x64、Qt 6、MSVC 2022、Ninja Release 下使用同一合成地形、全图取景和目标序列。窗口请求 1916 × 1040，普通缩放下顶视图和相机均为 658 × 372。最大图有 105,882 个固体，选中 105,881 个，移动量为 (1024, 1024, 128)。表中数值为毫秒。最大图的前后对照各独立运行三次，取中位数。

| 操作 | 原版 | 新版 | 测量条件 |
|---|---:|---:|---|
| 四视图画完全部面 | 2,102.69 | 429.34 | 从移回目标的首轮重绘结束到四个视图都显示细节，含 80 毫秒等待 |
| 换点再回原处，重新画完 | 2,103.78 | 452.12 | 两次换点之间停 100 毫秒 |
| 确认至提交完成，开启视图跟踪 | 893.90 | 793.85 | 重新开始后停 100 毫秒确认，未用提前准备的结果 |
| 确认至提交完成，常规 Vulkan | 1,021.68 | 949.57 | 直接点击，包含新场景的 Vulkan 帧准备 |
| 常规 Vulkan，目标停留 450 毫秒再点击 | 未测 | 878.30 | 单次，接手尚未完成的准备任务 |
| 常规 Vulkan，目标停留 1,800 毫秒再点击 | 未测 | 27.63 | 三次，均已准备好，表内只计点击以后的等待 |

确认耗时从鼠标点击到编辑器结束待处理状态。停留越久，越多校验和绘制可在点击前完成。提前准备消耗 CPU 和内存，不能把最后一行解释为全部工作只花了几十毫秒。没有对旧版补测相同停留时长。开启 GAMS_VIEW_TRACE 后编辑器不预制独立 Vulkan 相机帧，因此将带跟踪和常规路径分列。两种模式的三维视口均使用 Vulkan。没有测物理显示器的呈现延迟。

- [原版跟踪](../../build_qa/align-detail-1221/before1-23.log)和[新版跟踪](../../build_qa/align-detail-1221/after1-23.log)显示，三次视图准备中位数从 541 降至 436 毫秒，地图改写仍约 318 毫秒。侧视方向密集重叠的小面最耗时。原版每面交给 Qt 构造抗锯齿描边，新版对小面逐像素计算闭合路径边距，保留面内填充、实际顶点和裁剪。提交时复用最近的投影端点和边，只有同色选择层中连描边和手柄范围都已覆盖的固体才省去重画。
- [普通点击原版](../../build_qa/align-detail-1221/normal-before1-23.log) · [普通点击新版](../../build_qa/align-detail-1221/normal-after1-23.log) · [短暂停留](../../build_qa/align-detail-1221/viewed-23.log) · [充分停留](../../build_qa/align-detail-1221/held1-23.log)。每次先在四个目标间切换 12 次，CSV 的 input_us 量到鼠标事件返回，total_us 量到首轮 Qt UpdateRequest 完成。P95 取升序第 ⌈0.95×样本数⌉ 项。普通缩放切换目标仍约 6 毫秒，详细轮廓另行计时。
- 辅助测量各一次。[1,841 块](../../build_qa/align-detail-1221/after1-4.log)的完整轮廓从 195 降到 185 毫秒，确认从 60 到 59 毫秒。[35,881 块](../../build_qa/align-detail-1221/after1-12.log)从 854 到 272 毫秒，确认从 347 到 335 毫秒。[两倍缩放](../../build_qa/align-detail-1221/scaled-23.log)最大图的实际逻辑视口只有 181 × 164，不与普通缩放作横向性能比较。

## 正确性和限制

- [原预览](../../build_qa/align-detail-1221/before1-23-detail.png)和[新预览](../../build_qa/align-detail-1221/after1-23-detail.png)都有斜坡、缺口及独立方块。小面采用距离计算抗锯齿，边缘和转角的透明度有变化。用 Pillow 只读比较两张 1916 × 1040 的 RGB 截图，17,554 个像素有差异，其中 1,376 个像素的最大通道差超过 30。三档场景带跟踪的[提交后截图](../../build_qa/align-detail-1221/after1-23-committed.png)与各自原版逐像素一致，见[对照日志](../../build_qa/align-detail-1221/image-comparison.log)。
- 查看目标时和按 Esc 后检查草稿版本与原始字节。确认后逐个核对全部固体的上下界、目标固定、版本仅增加一次，整份 MAP 的 SHA-256 与同档原版相同，Ctrl+Z 一次恢复原始字节。[放弃准备中的任务、放弃已完成的任务后换点](../../build_qa/align-detail-1221/abandon-23.log)也使用这些断言。
- [普通缩放](../../build_qa/align-detail-1221/functional-1.log)和[两倍缩放](../../build_qa/align-detail-1221/functional-2.log)各通过 7 项，含独立练习图、跨视图、透明和隐藏、斜边及填充。[移动专项](../../build_qa/align-detail-1221/selection.log)通过 5 项，含连续移动、越界整批拒绝与过期输入。[旧 OpenGL 配置](../../build_qa/align-detail-1221/vulkan.log)下切图前后及 F5 均为 Vulkan。[模块检查](../../build_qa/align-detail-1221/modules.log) · [启动检查](../../build_qa/align-detail-1221/smoke.log) · [测试版哈希](../../build_qa/align-detail-1221/files.txt)。
- 优先让确认后的结果可直接使用。64 位、至少 6 个逻辑线程、选中至少 32,768 块、单 worldspawn、文件不超过 128 MiB 的未启用隐藏、隔离等筛选的场景才会在目标稳定约 250 毫秒后预备副本。只允许一个后台准备任务同时运行，放弃的任务可能仍需结束已开始的计算。确认时校验文档、修订、场景、纹理锁、位移和选择，视图有变化则重新检查投影。未验证真实地图、大量混合实体、内存峰值、低配设备或 x86 的速度。无外推估算。未做全量回归、打包或发布。
- 试验中发现[小面测试](../../build_qa/align-detail-1221/trial-test.log)在高分屏上超出快速绘制的面积范围，一次[构建](../../build_qa/align-detail-1221/prep-build.log)因 QtConcurrent 重载不匹配失败。改为传递基类线程池指针，测试把斜面固定成相同设备像素大小。随后[边缘断言](../../build_qa/align-detail-1221/wire-test.log)选中了高分屏下画笔仍能触及的位置，现核对三档笔宽的覆盖值和更远处的透明像素。[最终构建](../../build_qa/align-detail-1221/final-build.log)和上述专项均通过。

## 复现

[基线](../../build_qa/align-detail-1221/baseline.txt)是 56a1d5b 加已有 83 个未暂存项和 63 个未跟踪项，无暂存项。原版仅加入计时、文档校验和截图。新版使用相同的合成数据和操作。可在项目根目录新建独立工作区复现新版。先运行功能测试，再按下列设置分别运行压力用例。每个场景保留独立输出前缀。

```powershell
$b='build_qa/align-detail-repeat'
New-Item -ItemType Directory "$b/tmp" | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'; $env:UseSharedCompilation='false'; $env:QT_SCALE_FACTOR='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON *> "$b/config.log"
if ($LASTEXITCODE) {Get-Content "$b/config.log" -Tail 12; exit 1}
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=MapEditor.PointLink*:BeginnerGuide.PointLink*:ViewPerformance.PointLinkMask*:ViewPerformance.PointLinkDetail*'
foreach ($factor in 1,2){
    $env:QT_SCALE_FACTOR="$factor"
    $env:GAMS_ALIGN_SHOTS="$pwd/$b/functional-$factor"
    New-Item -ItemType Directory -Force $env:GAMS_ALIGN_SHOTS | Out-Null
    & "$b/gams_ui_tests.exe" $filter *> "$b/functional-$factor.log"
    Get-Content "$b/functional-$factor.log" -Encoding utf8 | Select-Object -Last 20
}
$env:QT_SCALE_FACTOR='1'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice' *> "$b/vulkan.log"
Get-Content "$b/vulkan.log" -Encoding utf8 | Select-Object -Last 10

$filter='--gtest_filter=BrushSelection.DenseWorldMatchesSingleTranslationAndKeepsCommentsGroupsAndTail:BrushSelection.PartialWorldMoveAndStretchPrepareOnlyChangedGeometry:BrushSelection.PreparedWorldMatchesRebuiltGeometryAndRejectsStaleInput:BrushSelection.ParallelMoveAndPasteRejectLastOutOfRangeMemberAtomically:BrushSelection.PartialWorldAcceptsConsecutiveDragsAndUndoesEachRelease'
& "$b/gams_ui_tests.exe" $filter *> "$b/selection.log"
rg 'PASSED|FAILED' "$b/selection.log"
$env:GAMS_LOAD_TRACE='1'
$env:GAMS_ALIGN_SAMPLES='12'
function Invoke-AlignmentCase([string]$name,[int]$columns=23) {
    $env:GAMS_ALIGN_COLUMNS="$columns"
    $env:GAMS_ALIGN_PERF="$pwd/$b/$name-$columns"
    & "$b/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.PointLinkTerrainPreview' *> "$b/$name-$columns.log"
    if ($LASTEXITCODE) {throw $name}
}
$env:GAMS_VIEW_TRACE=$env:GAMS_ALIGN_DETAIL='1'
Invoke-AlignmentCase after1 4
Invoke-AlignmentCase after1 12
foreach ($i in 1..3) {Invoke-AlignmentCase "after$i"}
$env:QT_SCALE_FACTOR='2'
Invoke-AlignmentCase scaled
$env:QT_SCALE_FACTOR='1'
$env:GAMS_VIEW_TRACE=$env:GAMS_ALIGN_DETAIL=$null
foreach ($i in 1..3) {Invoke-AlignmentCase "normal-after$i"}
$env:GAMS_ALIGN_HOLD_MS='450'
Invoke-AlignmentCase viewed
$env:GAMS_ALIGN_HOLD_MS='1800'
foreach ($i in 1..3) {Invoke-AlignmentCase "held$i"}
$env:GAMS_ALIGN_HOLD_MS=$null
$env:GAMS_VIEW_TRACE=$env:GAMS_ALIGN_DETAIL=$env:GAMS_ALIGN_ABANDON='1'
Invoke-AlignmentCase abandon
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:QT_SCALE_FACTOR='1'
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_PLUGIN_PATH="$pwd/$b"
$p=Start-Process -FilePath "$pwd/$b/gams.exe" -WorkingDirectory "$pwd/$b" -ArgumentList '--smoke-test' -PassThru -WindowStyle Hidden -Wait
"gams.exe --smoke-test exit=$($p.ExitCode)" | Tee-Object -FilePath "$b/smoke.log"
if($p.ExitCode -ne 0) {exit 1}
```

## 清理与交付

先保留报告、构建与测试日志、度量、截图和可运行测试版。仅核对本轮新建的独立目录，检查文件路径、重解析点、大小、写入时间和占用后，按[清单](../../build_qa/align-detail-1221/rebuildable.csv)清理编译中间文件、临时缓存、重复依赖和测试工具。合成 MAP 由测试临时目录自动移除。[核验](../../build_qa/align-detail-1221/cleanup.log)确认 448 项已移除，按实际文件长度合计 591,074,173 字节，约 563.69 MiB。保留运行时依赖和既有测试版。[清理后启动](../../build_qa/align-detail-1221/after-clean.log)退出码 0，程序哈希保持一致。检查[最终工作区](../../build_qa/align-detail-1221/final-status.txt)和 git diff --check，保留原有改动。
