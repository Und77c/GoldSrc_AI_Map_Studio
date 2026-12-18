# 第二十三轮复测

[实测结论](../../docs/performance/VULKAN_ROUND23.md)使用 Windows 实窗、MSVC 2022 x64、Qt 6.8.1、Ninja、Release 和 Python 3。只使用合成数据。基线是第二十二轮结束的工作区，包含当时未提交的改动。额外保留上轮基线 `round21.exe`，三版都带有 `r22lit` 统计及同一份计时前的 Qt 激活检查。在同一测试目录里先编译基线并保留 `baseline.exe`，再编译本轮。不能用原始提交直接替代基线。配置沿用[第二十轮](../round20/README.md)的 CMake 命令，把目录替换为 `build_qa/round23`，不需要编译桌面采样工具。

本机保留 `build_qa/round23/build.cmd`、`fix.py`、`all.cmd`、三版测试程序和原始 CSV、日志。从仓库根目录在 MSVC Developer PowerShell 下运行。仅重新汇总本机实测时，执行下列第一条命令。

```powershell
python -B benchmarks/round23/measure.py build_qa/round23/final build_qa/round23/final/check
$q = "$PWD/build_qa/round23"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = "1"
cmake --build "$q/bin" -j 8 --target gams_ui_tests gams
```

## 实窗对照

本机最终测量使用的文件 SHA-256 如下。重编译会改变可执行文件哈希。

| 文件 | SHA-256 |
| --- | --- |
| round21.exe | `86693F5B1F177ED7EC5E01E363EC092BFAA341DFF45BF8BF0F075AEF28BC4B41` |
| baseline.exe | `CAC54F53BEEE360495D85BD2E1DF9992D11C684069B96F39F46D654177E253BE` |
| gams_ui_tests.exe | `34631E3F05C42B0A92F38C5C8C39A0982C9E0990C5CD23C71B2176EBC357AE11` |
| Abyss_mdl.map | `65F2DAA74FDEBCA7BCDD7999BA8E9DD90A8F93E6AD85765D9AAB032CE72C75FF` |
| Reef.map | `C3F681701CC5B69721DEC0117D4A0EED496F38EE889F9402BD067EB9F8196F29` |

在新的 PowerShell 会话先设好上面的环境。重跑时用空目录，按旧、新、新、旧顺序分别测固定路线与实窗移动。窗口保持在前台，禁用额外追踪。诊断单独打开追踪。同一视点按步号配对，计时结果按版本合并，P95 取排序后第 ⌈0.95n⌉ 个。只对固定路线核对图像。脚本还检查视口大小、Vulkan、场景和测试结果。

```powershell
$raw = (New-Item -ItemType Directory "$q/replay" -ErrorAction Stop).FullName
$env:GAMS_BENCH_DIRECT = '0'
function Invoke-WalkRun ($label, $exe, $scene, $fixed) {
    $env:GAMS_MOTION_FIXED = "$fixed"
    $env:GAMS_MOTION_MAP = "$PWD/build_qa/round12/turbine/$scene.map"
    $env:GAMS_MOTION_CSV = "$raw/$label.csv"
    & "$q/bin/$exe.exe" --gtest_filter=ViewPerformance.MapMotion *> "$raw/$label.log"
    if ($LASTEXITCODE) { throw "检查 $label" }
}
foreach ($prefix in '', 'reef', 'live') {
    if ($prefix -eq 'reef') { Invoke-WalkRun ref1 round21 Reef 1 }
    foreach ($tag in 'Old1','New1','New2','Old2') {
        $exe = if ($tag.StartsWith('Old')) { 'baseline' } else { 'gams_ui_tests' }
        if (!$prefix) { Invoke-WalkRun ($tag.ToLowerInvariant()) $exe Abyss_mdl 1 }
        elseif ($prefix -eq 'reef') { Invoke-WalkRun "reef$tag" $exe Reef 1 }
        else { Invoke-WalkRun "live$tag" $exe Reef 0 }
    }
    if ($prefix -eq 'reef') { Invoke-WalkRun ref2 round21 Reef 1 }
}
$env:GAMS_PRESENT_TRACE = '1'
Invoke-WalkRun reefTraceNew gams_ui_tests Reef 1
Invoke-WalkRun reefTraceOld baseline Reef 1
Invoke-WalkRun traceNew gams_ui_tests Abyss_mdl 1
Invoke-WalkRun traceOld baseline Abyss_mdl 1
Remove-Item Env:GAMS_PRESENT_TRACE
python -B benchmarks/round23/measure.py $raw "$raw/results"
```

[reef.csv](reef.csv) 额外比较第 21、22、23 轮在 Reef 的相同视点和相同操作，前后各插入一次第 21 轮作参照。每版合并两次。程序沿用 [第 22 轮的分段统计](../round22/summarize.py) 和 [第 21 轮的计时校验](../round21/compare.py)。

[summary.csv](summary.csv) 是合并数据。[steps.csv](steps.csv) 逐步列出两版各两次的原始绘制毫秒数，第二圈步号已减去 128。[diagnostic.csv](diagnostic.csv) 为两图各自单次追踪的累计值，包含计时之外的截图重绘。每圈的第 0 步和 Reef 首圈第 124 步单列，已包含在对应整圈中。实窗 `moving` 只取位置变化的步行间隔，`flight` 包括同一位置转向的帧。

[brushes.csv](brushes.csv) 在诊断运行里只保留进入、首圈和第二圈的计时帧。`brushes_us` 为笔刷准备的总微秒数，`sample_us` 计 `sampleSurfaces`，包括缓存查询。`submit_us` 是 CPU 组织面顶点和材质批次的耗时。`other_us` 为相减后的余量，含可见性、顶点变换和其他准备工作。`queued_faces` 是真正进入队列的面数，`submitted_faces` 是剔除后送给 GPU 绘制接口的面数。剔除在入队前和提交前各执行一次。

## 相关回归

在未设置测量变量的窗口设好 Qt 环境。以下命令会新建地形计时文件，复跑需换一个未使用的文件名。

```powershell
$env:GAMS_TERRAIN_CSV="$PWD/build_qa/round23/terrain-recheck.csv"
$env:GAMS_BOUNDARY_QA="1"
$env:GAMS_TURBINE="$PWD/build_qa/round12/turbine"
$env:GAMS_SOAK_SECONDS="12"
$env:GAMS_ENDURANCE_ASSETS="$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_SECONDS="8"
$env:GAMS_EDIT_BENCH="$env:GAMS_TURBINE/Reef.map"
$env:GAMS_PERF_BSP="$PWD/tests/fixtures/compiled/room.bsp"
$group="ViewPerformance.*:WalkEntities.*:Vulkan*.*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:EditorLayoutTest.*Renderer*:EditorLayoutTest.Vulkan*:EditorLayoutTest.*Walk*:EditorWalkControls.*:BspTransfer.Vulkan*:BspWorkspace.Vulkan*:MapEditor.PerspectiveDragsVisibleModelAndSpritePixelsWithSharedDestinationWire:TextureLights.*:EditorLayoutTest.ClickingVisibleModel*:EditorLayoutTest.*PointCube*:EditorLayoutTest.GridWirePose*:EditorLayoutTest.ModelSettingsDraw*:MapEditor.ClipVisibilityControlsDrawingAndPickingWithoutEditingMap:MapEditor.MeasureDistancePicksTwoObjectsWithoutMovingOrEditingThem:EntityLink.FourViewPickOrderContextMenuKeyboardAndUndo:WireRasterTest.*-ViewPerformance.MapMotion"
& build_qa/round23/bin/gams_ui_tests.exe "--gtest_filter=$group" --gtest_output=xml:build_qa/round23/reg-recheck.xml *> build_qa/round23/reg-recheck.log
Get-Content build_qa/round23/reg-recheck.log -Tail 19
```

针对性用例、两版超时复测与窗口组复测在独立窗口只设 Qt 环境和 `$q`。均沿用原测试等待上限。

```powershell
& "$q/bin/gams_ui_tests.exe" "--gtest_filter=WalkEntities.WalkBatch*:WalkEntities.VulkanLate*:WalkEntities.FixedTurn*:WalkEntities.VulkanTurn*:WalkEntities.VulkanWalkSkips*:WalkEntities.*Shadow*:WalkEntities.*Light*:WalkEntities.SplitWall*:WalkEntities.WalkCoverage*"
foreach ($filter in 'EditorLayoutTest.WalkFpsCountsFreshFramesAndResetsBetweenSessions',
                    'WalkEntities.F5ManagerOpensTwoDoorsInSequenceFromButtonOrTrigger') {
    foreach ($exe in 'baseline','gams_ui_tests') {
        & "$q/bin/$exe.exe" "--gtest_filter=$filter" --gtest_repeat=3
    }
}
& "$q/bin/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.*Renderer*:EditorLayoutTest.Vulkan*:EditorLayoutTest.*Walk*"
```
