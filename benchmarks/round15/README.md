# 第十五轮同负载动画测试

所有输入均为合成数据。在项目根目录运行，复用第十四轮的 24 个 MDL 和 48 个 SPR。测试窗口要求 Windows 主屏 1920×1080 和 100% 缩放。不要同时运行两份压测。Python 需要 psutil 和 pywin32。使用新日志名以保留已有测量。

## 固定轨迹

```powershell
$q = "$pwd/build_qa/round15"
$bin = "$pwd/build_qa/round13/clean"
$exe = "$bin/gams_ui_tests.exe"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:GAMS_ENDURANCE_ASSETS = "$pwd/build_qa/round14/assets"
if (!(Test-Path $env:GAMS_ENDURANCE_ASSETS)) { python -B benchmarks/round14/fixtures.py }
cmake --build $bin --target gams_ui_tests gams -j 8
$test = "--gtest_filter=ViewPerformance.VulkanAnimatedEndurance"
$env:GAMS_ENDURANCE_CYCLES = "2"
& $exe $test *> "$q/repeat.log"
$env:GAMS_ENDURANCE_CYCLES = "1"
$env:GAMS_ENDURANCE_EXACT = "1"
$env:GAMS_ENDURANCE_COMPARE = "1"
& $exe $test *> "$q/repeat-exact.log"
Remove-Item Env:GAMS_ENDURANCE_CYCLES,Env:GAMS_ENDURANCE_EXACT,Env:GAMS_ENDURANCE_COMPARE
```

编译使用 MSVC 2022、Qt 6.8.1 和 Ninja Release。第十四轮的 [轨迹和字段说明](../round14/README.md)仍适用。每轮 192 帧，比较程序使用相同视点、动画时间、选择状态和分辨率。摘要及点选会占用下一帧的时间，正式长测关闭两项探针。单独启用 EXACT 时，另一台 Vulkan 渲染器在同一进程中关闭纹理批处理、精灵并行准备和动态模型常驻更新，逐帧比较完整图像、三角形数和可见模型数。COMPARE 在六个时刻单独启用 CPU 混合检查。两项检查的耗时不计入速度结论。

## 长测和屏幕采样

```powershell
python -B benchmarks/round15/measure.py $exe screen-repeat 50 --desktop
python -B benchmarks/round15/measure.py $exe soak-repeat 720 --direct
python -B benchmarks/round15/measure.py $exe readback-repeat 180
python -B benchmarks/round14/summarize.py "$q/soak-repeat.log" "$q/readback-repeat.log" --minutes --out "$q/repeat-minutes.csv"
```

直出和回读按 Windows 进程编号采集专用显存、工作集和私有内存。桌面采样使用已有的独立测量程序 `build_qa/round12/display_clock.exe`，第 6 秒开始观察主屏中央 36 秒，持续验证窗口归属。桌面统计只保留覆盖率至少 90% 且相邻采样带像素摘要不同的记录。屏幕刷新、程序提交与 GPU 耗时是三种不同的量。

## 编辑器实窗

```powershell
if (!(Test-Path "$q/viewport")) { python -B benchmarks/round15/scene.py }
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$q/viewport/crowd.map"
$env:GAMS_BENCH_CROWD = "1"
$env:GAMS_VIEW_TRACE = "1"
$env:GAMS_BENCH_MAP = "1"
$env:GAMS_BENCH_ANIM = "1"
$env:GAMS_BENCH_NATIVE = "1"
$env:GAMS_BENCH_DIRECT = "1"
$env:GAMS_BENCH_EXTERNAL_MS = "15000"
$env:GAMS_BENCH_IDLE_TIMING = "$q/idle-repeat.csv"
& $exe "--gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark" *> "$q/idle-repeat.log"
```

另将 DIRECT 设为 0 并更换日志名，测量关闭直接呈现时的重绘间隔。编辑器用同一批输入按相同坐标生成 40,960 个实体，使用实际时间播放，开启纹理过滤，镜头静止在 (−16, 0, 64)，水平视角 73°。这项测量包含 Qt 的重绘调度，独立于上方的固定轨迹。日志时间戳记录进入相机视口绘制事件的时刻。

完整 MAP 文本超出解析器的 262,144 节点限制。生成器保留影响画面的模型、位置、比例、MDL 角度与皮肤以及精灵播放速度。设置 `GAMS_BENCH_CROWD` 开关后，测试用例在编辑器内存里的场景补充每个精灵的混合模式和透明度，结束时再次核对。该开关仅用于这份合成输入，原文和解析上限保持不变。

本机 `check.py` 使用 QA 目录中的 `base.log` 和 `clip.log` 做逐帧配对，并读取 `screen.desktop.csv` 和 `idle-*.csv`。执行 `python -B benchmarks/round15/check.py build_qa/round15/result` 生成配对、间隔和各版汇总表。输出文件应当尚不存在。

汇总中的 base 为本轮起点，spr 为精灵改动，pose 加入骨骼局部更新，slots 再加入材质复用，clock 调整编辑器重绘，clip 为最后的裁剪和排序调整。screen 和 soak 使用 slots 版。readback 为 clock 版。verified 和 verified-read 使用最终版，时长分别为 240 秒和 120 秒。idle-clipped 和 idle-clipped-direct 是最终版编辑器实窗复测。

## 相关回归

在新终端按第一节配置 Qt 和程序路径，保持长测和实窗开关未设置。补充回归使用第十一、十二轮的合成输入。

```powershell
& $exe '--gtest_filter=ViewPerformance.*:Vulkan*.*:OpenGL*.*:Hardware/BrushRendererTest.*:SoftwareOverlay.*:EditorLayoutTest.*Renderer*:EditorLayoutTest.Vulkan*:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.WalkFpsCountsFreshFramesAndResetsBetweenSessions:EditorLayoutTest.*Model*:EditorLayoutTest.*Sprite*:MapEditor.PerspectiveDragsVisibleModelAndSpritePixelsWithSharedDestinationWire:MapEditor.SelectedModelAndSpriteArrowsMoveOnlyTheirWorldAxis'
$env:GAMS_TURBINE = "$pwd/build_qa/round11/turbine"
$env:GAMS_SOAK_SECONDS = "12"
$env:GAMS_BOUNDARY_QA = "1"
$env:GAMS_EDIT_BENCH = "$env:GAMS_TURBINE/Reef.map"
& $exe '--gtest_filter=ViewPerformance.Round11TurbineMatrix:ViewPerformance.Round11SceneSwitchSoak:ViewPerformance.VulkanBudgetBoundariesAndVisibleTail:ViewPerformance.EditTiming'
$env:GAMS_TURBINE = "$pwd/build_qa/round12/turbine"
& $exe '--gtest_filter=ViewPerformance.PointSamplingMatchesVulkanFixtureWithCulling'
```
