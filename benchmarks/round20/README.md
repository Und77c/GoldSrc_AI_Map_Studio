# 第二十轮复测

从仓库根目录运行。只使用独立测试目录和项目的合成素材。[报告](../../docs/performance/VULKAN_ROUND20.md)说明计时和验收条件。

## 构建

本机使用 MSVC 2022 x64 Developer PowerShell、Qt 6.8.1、Ninja、Python 3.13、pywin32 和 psutil。基线包括第 19 轮结束时尚未提交的工作，不能直接用 `550f813` 代替。两次构建只改变本轮的源码和测试，基线构建后将其测试程序另存为同目录 `before.exe`。本机保留了 `build_qa/round20/build.cmd`、`fix.py`、`clock.cmd` 和两个程序。中文 MSVC 环境检查 `rules.ninja` 的 `msvc_deps_prefix` 与编译器实际输出一致。

```powershell
$q = "$PWD/build_qa/round20"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = "1"
cmake -S . -B "$q/bin" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_release/publish-beta13-dec11/host-qsb/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON "-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /nologo"
cmake --build "$q/bin" -j 8 --target gams_ui_tests gams
cl /nologo /std:c++20 /O2 /EHsc tools/performance/display_clock.cpp "/Fo$q/clock.obj" "/Fe$q/display_clock.exe" d3d11.lib dxgi.lib dwmapi.lib user32.lib
```

## 原生 1080p 点选

主屏 1920×1080、120 Hz，测试独占前台时运行。脚本只给测试窗口投递鼠标消息。检测到其他输入、焦点丢失、窗口变化或 `build_qa/round20/secondary.stop` 会停止。新建标签目录，保留原始日志和采样带。每次复跑请换一个未用的字母数字前缀，汇总文件也拒绝覆盖。

```powershell
$b = 'benchmarks/round20'
$target = New-Item -ItemType Directory "$q/recheck" -ErrorAction Stop
foreach ($tag in 'old1','new1','new2','old2','old3','new3') {
    $exe = if ($tag.StartsWith('old')) { 'before.exe' } else { 'gams_ui_tests.exe' }
    python -B "$b/wire.py" "r$tag" $exe
    if ($LASTEXITCODE) { throw "检查 r$tag" }
}
python -B "$b/measure.py" $target.FullName before,rold1,rold2,rold3 after,rnew1,rnew2,rnew3
```

原始六轮使用 old1、new1、new2、old2、old3、new3。直接复核时可用以上汇总命令去掉各标签的 r 前缀。脚本读取 DXGI 的 LastPresentTime，核对 600×4 采样带摘要、命中、选择和 Qt 绘制记录。点选结果见 `clicks.csv`，滚轮结果见 `frames.csv`。

## 合成大场景

使用第十二轮留存的第十一轮合成素材。每轮完整运行 `ViewPerformance.MapMotion`，原始 CSV、日志在测试目录中。下例用新文件复测两次。

```powershell
$env:GAMS_BENCH_DIRECT = '0'
$env:GAMS_MOTION_FIXED = '1'
$env:GAMS_MOTION_MAP = "$PWD/build_qa/round12/turbine/Abyss_mdl.map"
foreach ($tag in 'before1','after1','after2','before2') {
    $exe = if ($tag.StartsWith('before')) { 'before.exe' } else { 'gams_ui_tests.exe' }
    $env:GAMS_MOTION_CSV = "$target/$tag.csv"
    & "$q/bin/$exe" --gtest_filter=ViewPerformance.MapMotion *> "$target/$tag.log"
    if ($LASTEXITCODE) { throw "检查 $tag" }
}
python -B "$b/motion.py" $target.FullName before1,before2 after1,after2 "$target/motion.csv"
```

本机最初的 after1 未进入 F5，保留在测试目录中。下列三个命令复核实际完成的两组对照，输出到另一个空目录。

```powershell
$out = New-Item -ItemType Directory "$q/verify-motion" -ErrorAction Stop
python -B "$b/motion.py" $q before1,before2 after2,after3 "$out/motion.csv"
python -B "$b/motion.py" $q before3,before4 after4,after5 "$out/repeat.csv"
python -B "$b/motion.py" $q before1,before2,before3,before4 after2,after3,after4,after5 "$out/combined.csv"
```

## 相关回归

从新 PowerShell 会话设置上面的 Qt 环境，选择未用的地形 CSV 名和日志名。使用第 12 轮合成 turbine、[第 14 轮合成动画资产](../round14/fixtures.py)及仓库自带的 room.bsp。

```powershell
$env:GAMS_TERRAIN_CSV="$PWD/build_qa/round20/recheck-terrain.csv"
$env:GAMS_BOUNDARY_QA="1"
$env:GAMS_TURBINE="$PWD/build_qa/round12/turbine"
$env:GAMS_SOAK_SECONDS="12"
$env:GAMS_ENDURANCE_ASSETS="$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_SECONDS="8"
$env:GAMS_EDIT_BENCH="$env:GAMS_TURBINE/Reef.map"
$env:GAMS_PERF_BSP="$PWD/tests/fixtures/compiled/room.bsp"
$group="ViewPerformance.*:WalkEntities.*:Vulkan*.*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:EditorLayoutTest.*Renderer*:EditorLayoutTest.Vulkan*:EditorLayoutTest.*Walk*:EditorWalkControls.*:BspTransfer.Vulkan*:BspWorkspace.Vulkan*:MapEditor.PerspectiveDragsVisibleModelAndSpritePixelsWithSharedDestinationWire:TextureLights.*:EditorLayoutTest.ClickingVisibleModel*:EditorLayoutTest.*PointCube*:EditorLayoutTest.GridWirePose*:EditorLayoutTest.ModelSettingsDraw*:MapEditor.ClipVisibilityControlsDrawingAndPickingWithoutEditingMap:MapEditor.MeasureDistancePicksTwoObjectsWithoutMovingOrEditingThem:EntityLink.FourViewPickOrderContextMenuKeyboardAndUndo:WireRasterTest.*-ViewPerformance.MapMotion"
& build_qa/round20/bin/gams_ui_tests.exe "--gtest_filter=$group" --gtest_output=xml:build_qa/round20/recheck-reg.xml *> build_qa/round20/recheck-reg.log
Get-Content build_qa/round20/recheck-reg.log -Tail 19
```
