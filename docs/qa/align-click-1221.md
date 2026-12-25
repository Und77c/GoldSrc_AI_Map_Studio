# 顶点对齐移动 · 直接点击确认 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-align-click-1221) · [逐次测量](../../build_qa/align-click-1221/comparison.csv) · [输入和绘制](../../build_qa/align-click-1221/summary.csv) · [原始证据目录](../../build_qa/align-click-1221/)

## 实测结论

选择 105,881 个合成固体，起点选好后直接点击目标，没有提前悬停。交付版的地图提交中位耗时从 948.58 降至 383.79 毫秒，减少约 60%。此时草稿版本已增加一次，可以撤销。四视图最终刷新从 954.83 降至 926.75 毫秒。主要收益来自不用等全部视图画完就可以继续操作。

同一配置各 3 次，单位毫秒。点击计时从发出鼠标点击开始。事件返回是处理完鼠标事件，首轮重绘包含 Qt 的 UpdateRequest，提交完成要求待处理编辑已结束且版本已变更，最终刷新还等待视图任务交回结果并处理重绘。

| 无悬停点击 | 原版中位数 | 交付版中位数 |
|---|---:|---:|
| 鼠标事件返回 | 4.62 | 5.51 |
| 点击到首轮重绘 | 7.07 | 15.20 |
| 点击到可撤销 | 948.58 | 383.79 |
| 点击到最终重绘 | 954.83 | 926.75 |
| 5 毫秒界面计时器的最大间隔，每轮取最大值再取中位数 | 42.98 | 45.36 |

[旧版](../../build_qa/align-click-1221/direct-before1-23.log) · [新版第 1 次](../../build_qa/align-click-1221/verify1-23.log) · [第 2 次](../../build_qa/align-click-1221/verify2-23.log) · [第 3 次](../../build_qa/align-click-1221/verify3-23.log)。CSV 中 direct-before 是旧版，verify 是交付版。首轮重绘多用了约 8 毫秒，新增绿色位置反馈。过渡图是各个固体的投影范围，3D 在上一帧上叠加，近处或斜面可有偏差。旧版只在视图完成后提交。新版让文档提交和最终显示分开。未测物理显示器延迟或持续帧率。

- [指到目标就确认](../../build_qa/align-click-1221/after1-23.log)同样没有额外停留，三次提交中位数从 983.12 到 385.71 毫秒，最终重绘从 989.81 到 935.80 毫秒。[停留 450 毫秒](../../build_qa/align-click-1221/partial-23.log)后点击到提交 171.56 毫秒，[停留 1.8 秒](../../build_qa/align-click-1221/held-23.log)后为 10.21 毫秒，各一次，均不计点击前停留。
- 小场景各一次。[35,881 块](../../build_qa/align-click-1221/after1-12.log)提交从 387.65 到 136.96 毫秒，但最终重绘从 395.11 增至 436.54 毫秒。[1,841 块](../../build_qa/align-click-1221/after1-4.log)走原流程，提交从 59.52 到 64.87 毫秒。单次差异不能说明稳定趋势。
- 直接确认的提前提交适用于普通选择工具中至少 32,768 个选中固体、单 worldspawn、无隐藏筛选和遗漏、可以独立生成相机帧的场景。移动先校验、生成几何和索引，再发布。绘制使用独立快照。完整视图接收前会检查文档、版本、场景、选区和任务归属。大批静态不透明面沿用 Vulkan 的面上传和高亮区间，复用相邻面的材质查找。
- [初次拆分](../../build_qa/align-click-1221/defer-23.log)误把拖动显示偏好当作实际拖动，前台重复绘制，计时器最长间隔达到 1,612 毫秒。改为核对任务和真实位移后[恢复](../../build_qa/align-click-1221/adapt-23.log)。[呈现跟踪实验](../../build_qa/align-click-1221/profile-23.log)不能独立准备相机帧，最终已在加速条件中排除这种情况。[轮廓专项](../../build_qa/align-click-1221/detail-23.log)追踪模式下停稳约 416 毫秒画完整轮廓。

## 正确性与未验证范围

- [刚提交时的过渡画面](../../build_qa/align-click-1221/freshundo-23-interim.png)和[立即撤销日志](../../build_qa/align-click-1221/freshundo-23.log)。新位置和目标不动均已断言，后台绘制还没结束就按 Ctrl+Z。旧结果到达时 current=0，原始字节和所有固体的上下界均恢复。另测[中途取消和换点](../../build_qa/align-click-1221/abandon-23.log)及[两倍缩放](../../build_qa/align-click-1221/freshscaled-23.log)，通过。
- 常规提交逐个核对移动 (1024, 1024, 128)、目标位置固定、版本只增加一次和一次撤销。独立计算的提交后 MAP 哈希与同档基线一致。用 Pillow 只读比较[原版](../../build_qa/align-click-1221/direct-before1-23-committed.png)与[交付版](../../build_qa/align-click-1221/verify1-23-committed.png)的 RGB 像素，三次最大图的四个视口均一致，1,038 个差异像素仅在工具栏。小图有状态栏差异。[截图比较](../../build_qa/align-click-1221/image-comparison.log)中 detail 使用视图跟踪，和非跟踪模式的相机时序不同，与[上轮同模式](../../build_qa/align-detail-1221/before1-23-committed.png)比较，[提交后整张图一致](../../build_qa/align-click-1221/trace-comparison.log)。
- [普通](../../build_qa/align-click-1221/functional-1.log)和[两倍缩放](../../build_qa/align-click-1221/functional-2.log)各 8 项通过。含双材质场景下常规和快速 Vulkan 画面比较、选区缺口、跨视图和新手练习。[移动和 Vulkan 选择专项](../../build_qa/align-click-1221/selection.log)7 项通过。[保留旧 OpenGL 配置的验证](../../build_qa/align-click-1221/vulkan.log)确认 3D、F5、切换地图后均走 Vulkan。[模块检查](../../build_qa/align-click-1221/modules.log)未发现文件名包含 OpenGL 的文件。[启动检查](../../build_qa/align-click-1221/smoke.log) · [程序校验值](../../build_qa/align-click-1221/files.txt)。
- 以上均为本机合成场景实测，无外推估算。未验证真实地图、混合实体大图、其他硬件、x86、内存峰值和所有连续编辑组合。仅专项验证，未做回归、打包或发布。

## 条件和复现

Windows x64、MSVC 2022、Ninja Release、Qt 6、GoogleTest，AMD Ryzen 5 5600X 和 NVIDIA RTX 5070。以 [56a1d5b 加现有改动](../../build_qa/align-click-1221/baseline.txt)为基线，83 个已修改文件、64 个未跟踪文件，无暂存项。基线加入测量后再改实现。[配置](../../build_qa/align-click-1221/config.log) · [首次构建](../../build_qa/align-click-1221/build.log) · [专项构建](../../build_qa/align-click-1221/final-build.log) · [交付构建](../../build_qa/align-click-1221/release-test-build.log)。最后一次仅整理变量名称、给过渡图层补齐与悬停预览一致的像素上限。重新测了无悬停确认、提前撤销和两倍缩放。

[合成测试](../../tests/integration/terrain_motion.cpp)每次生成山体、岩石、桥、路面与两个定位块，取景后框选，窗口请求 1916 × 1040，普通缩放顶视图和相机各 658 × 372。先在四个目标之间轮换 12 次。设置 GAMS_ALIGN_DIRECT 时再退出并重新选起点，直接向目标发送点击，不发送目标移动事件。未设置时发出最后一次悬停并在本轮重绘结束后立即确认。GAMS_LOAD_TRACE 输出分段计时。GAMS_VIEW_TRACE 会改变原有的相机帧准备流程，只用于单独核查轮廓。下列命令在项目根目录复现新版，运行时需用尚未存在的独立目录。

```powershell
$b='build_qa/align-click-repeat'
New-Item -ItemType Directory "$b/tmp" | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'; $env:UseSharedCompilation='false'; $env:QT_SCALE_FACTOR='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON *> "$b/config.log"
if ($LASTEXITCODE) {Get-Content "$b/config.log" -Tail 12; exit 1}
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=MapEditor.PointLink*:BeginnerGuide.PointLink*:ViewPerformance.PointLinkMask*:ViewPerformance.PointLinkDetail*:ViewPerformance.PointLinkDenseUpload*'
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

$filter='--gtest_filter=ViewPerformance.VulkanSelectionCoalescesAdjacentBrushesAndPreservesGaps:ViewPerformance.VulkanStreamedSelectionPreservesAnimatedAndTransparentBrushOrder:BrushSelection.DenseWorldMatchesSingleTranslationAndKeepsCommentsGroupsAndTail:BrushSelection.PartialWorldMoveAndStretchPrepareOnlyChangedGeometry:BrushSelection.PreparedWorldMatchesRebuiltGeometryAndRejectsStaleInput:BrushSelection.ParallelMoveAndPasteRejectLastOutOfRangeMemberAtomically:BrushSelection.PartialWorldAcceptsConsecutiveDragsAndUndoesEachRelease'
& "$b/gams_ui_tests.exe" $filter *> "$b/selection.log"
rg 'PASSED|FAILED' "$b/selection.log"
$env:GAMS_LOAD_TRACE='1'
$env:GAMS_ALIGN_SAMPLES='12'
function Invoke-ClickCase([string]$name,[int]$columns=23) {
    $env:GAMS_ALIGN_COLUMNS="$columns"
    $env:GAMS_ALIGN_PERF="$pwd/$b/$name-$columns"
    & "$b/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.PointLinkTerrainPreview' *> "$b/$name-$columns.log"
    if ($LASTEXITCODE) {throw $name}
}
$env:GAMS_ALIGN_DIRECT='1'
foreach ($i in 1..3) {Invoke-ClickCase "verify$i"}
Invoke-ClickCase after1 4
Invoke-ClickCase after1 12
$env:GAMS_ALIGN_UNDO_EARLY=$env:GAMS_ALIGN_INTERIM='1'
Invoke-ClickCase freshundo
$env:GAMS_ALIGN_UNDO_EARLY=$env:GAMS_ALIGN_INTERIM=$null
$env:QT_SCALE_FACTOR='2'
Invoke-ClickCase freshscaled
$env:QT_SCALE_FACTOR='1'
$env:GAMS_ALIGN_DIRECT=$null
foreach ($i in 1..3) {Invoke-ClickCase "after$i"}
$env:GAMS_ALIGN_HOLD_MS='450'
Invoke-ClickCase partial
$env:GAMS_ALIGN_HOLD_MS='1800'
Invoke-ClickCase held
$env:GAMS_ALIGN_HOLD_MS=$null
$env:GAMS_ALIGN_ABANDON='1'
Invoke-ClickCase abandon
$env:GAMS_ALIGN_ABANDON=$null
$env:GAMS_VIEW_TRACE=$env:GAMS_ALIGN_DETAIL='1'
Invoke-ClickCase detail
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:QT_SCALE_FACTOR='1'
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_PLUGIN_PATH="$pwd/$b"
$p=Start-Process -FilePath "$pwd/$b/gams.exe" -WorkingDirectory "$pwd/$b" -ArgumentList '--smoke-test' -PassThru -WindowStyle Hidden -Wait
"gams.exe --smoke-test exit=$($p.ExitCode)" | Tee-Object -FilePath "$b/smoke.log"
if($p.ExitCode -ne 0) {exit 1}
```

## 清理核验

先保留报告、截图、日志、测量和交付物。逐项核对本轮独立目录下的实际路径、重解析点、大小、写入时间与占用，按[生成清单](../../build_qa/align-click-1221/rebuildable.csv)清理可再生成的中间文件、测试程序、重复依赖及缓存。合成地图由临时目录自动清除。[核验](../../build_qa/align-click-1221/cleanup.log)移除 448 项，按文件长度合计 591,769,134 字节，约 564.36 MiB。[清理后启动检查](../../build_qa/align-click-1221/after-clean.log)退出码 0，程序哈希不变。复查[工作区](../../build_qa/align-click-1221/final-status.txt)和差异，git diff --check 通过。没有改写真实地图或清理旧版。
