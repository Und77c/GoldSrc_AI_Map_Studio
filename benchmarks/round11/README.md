# 第十一轮复测

在仓库根目录运行。测试仅使用 build_qa 下的独立副本。桌面采集需要空闲的 1920×1080 主屏，测试进程会占用前台，移动鼠标并向自己的窗口发送输入。在其他应用需要操作时不要开始。J.A.C.K. 使用隔离副本和独立的 Administrator 配置，不要指向安装目录。

## 本机数据

原始目录为 build_qa/round11。测试程序是 clean/gams_ui_tests.exe，测试版主程序是 clean/gams.exe。clean.cmd 中保留 MSVC 和 CMake 配置。turbine、Editor、WireJack、proof.exe、hud.exe、prism_ui.exe 和 prism_wire.exe 均从 build_qa/prism-lagoon-1216 复制而来。display_clock.exe 来自 build_qa/vk-perf-r4。单个成功目录含 complete、launch.log、events.csv、resources.json、display.csv 和逐帧采样带 display.csv.bgra。proof.csv.bgra 是预热前的抽样截图。hud.csv.bgra 是独立采集的 NVIDIA 右上角区域。有些探索批次早于统一脚本，只在本机保留。

```powershell
$qa = "$pwd/build_qa/round11"
& "$qa/clean.cmd"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
& "$qa/clean/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.*:*BrushRendererTest*:*Vulkan*:*OpenGL*:*WalkGpu*:*RendererChoice*:*MainViewport*:*FourViews*:*PerformancePanelDistance*:*OverlappingGridBrushes*:*TexturedCameraKeeps*:*ClickingVisibleModel*:*PurplePointCube*:*GridWirePose*:*RestoreModeAndDraw*:*RendererMenuMigrates*:-*BspRoute*:*EditTiming*:*TurbineMatrix*:*SceneSwitchSoak*'
& "$qa/clean/gams_ui_tests.exe" '--gtest_filter=BrushSelection.*:ComponentTransform.*:EditorWalkControls.*:EditorLayoutTest.Walk*:EditorLayoutTest.MapModelsProject*:EditorLayoutTest.EnvSpriteRendersTimed*:EditorLayoutTest.ModelSettingsDraw*:EditorLayoutTest.GoToSourceBrush*:EditorLayoutTest.MagnifierLeaves*:EditorLayoutTest.TargetLinkToggle*:EditorLayoutTest.TeleportArrow*:MapEditor.ClipVisibilityControls*:MapEditor.MeasureDistance*:*SelectionDragsUpdateBothWires*:*PerspectiveWireFollowsDrag*:*StretchShowsTargetWire*'
$env:GAMS_TURBINE = "$qa/turbine"
$env:GAMS_TURBINE_IMAGES = "$qa/images"
& "$qa/clean/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.Round11TurbineMatrix'
$env:GAMS_SOAK_SECONDS = '1800'
& "$qa/clean/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.Round11SceneSwitchSoak'
python -B benchmarks/round11/matrix.py primary
python -B benchmarks/round11/matrix.py extend
python -B benchmarks/round11/matrix.py picking
python -B benchmarks/round11/matrix.py motion
python -B benchmarks/round11/matrix.py controls
python -B benchmarks/round11/matrix.py wiremotion
python -B benchmarks/round11/matrix.py fixtures
python -B benchmarks/round11/analyze.py
python -B benchmarks/round11/check.py
python -B tools/performance/test_display.py
```

matrix.py 遇到已完成的同名记录会复用。单独复测请用新的标签，例如以下命令。

```powershell
python -B benchmarks/round11/replay.py build_qa/round11 check_wire gams --exe clean/gams_ui_tests.exe --scene Abyss --api vulkan --mode 4 --warm 10 --seconds 30 --direct 1 --gpu --snapshots --hud
```

模式 0、4、5、6 分别对应带阴影纹理、线框、实色、纹理。参数 --direct 1 仅适用于 Vulkan。上方列出的是首批测试的复现命令，包含历史 GAMS OpenGL 场景。只复核八图续测时使用下方命令，无须启动首批任务。

## 续测八张对照图

2026-12-16 已核验 [192 轮移动记录](secondary_runs.csv)和 [64 组汇总](secondary_comparison.csv)，每组三轮。按 tag 在 build_qa/round11 下查找各轮的事件、桌面像素带、截图和日志。中断的 ja00_Surge_move_30 已用 retry1 替代。早期探索记录 oldjackwire1 的 906 条输入晚于最后一次采样，oldgamstex1 仅发出 3,551 条输入，均未入选。

在仓库根目录使用下面的命令。第一条只核对现有结果。第三条仅在有缺失轮次时启动桌面采样，第四条在所有批次结束后汇总。最后一条核对素材、模式和两张数据表，并从 Reef 线框及实色的 12 轮原始采样带复算[阈值对照](reef_thresholds.csv)。各列为 30 秒内的变化次数，按 1、60、120 个像素分别与各自上一次有效画面比较，最大通道色差门槛均为 5。正式数据仍使用 120 像素。不要同时运行两套桌面测试。

```powershell
python -B benchmarks/round11/secondary.py
python -B benchmarks/round11/test_secondary.py
python -u -B benchmarks/round11/secondary.py --run
python -B benchmarks/round11/secondary.py --summarize
python -B benchmarks/round11/check.py --secondary
```

按用户调整后的范围，八张对照图只测 GAMS Vulkan 和 J.A.C.K.，各四种模式、三轮独立进程，共 192 轮、64 组。已有 GAMS OpenGL 数据保留，不再追加该后端的性能测试。第二轮颠倒顺序。复用已通过检查的八组 Vulkan 纹理 control 记录。每轮预热 10 秒，移动 30 秒。启动前核对素材哈希、显示模式与桌面空闲时间。检测到外部输入或在 `build_qa/round11` 放入 `secondary.stop` 时让出桌面。恢复时先确认桌面可用、停止文件已撤下，再运行同一命令。中断后保留原目录，重测使用新后缀。

每轮检查 3,600 条输入的顺序、方向和时刻。单条误差超过一个 120 Hz 刷新周期、采样时间未覆盖移动窗口、DXGI 合并帧或采样带字节数异常，都不计入对照。另查 GAMS 的实际后端、模式和 Vulkan 直出，J.A.C.K. 使用对应模式的截图颜色核验。首个有效样本进入 `secondary_runs.csv`，满三轮的组合进入 `secondary_comparison.csv`。不跨进程计算帧间隔。数据不完整时汇总命令返回非零状态。主场景表仍由 `analyze.py` 单独生成。

## 读表

- bf 表示优化前，vk 表示 Vulkan，gl 表示 GAMS OpenGL，ja 表示 J.A.C.K.。运动记录按首条计划输入之后的时间窗截取。DXGI 采样使用项目 compare_display.py，相邻有效采样带中至少 120 个像素的最大通道差达到 5 才计一次。每秒 120 条滚轮消息，40 步换向。两端发送的滚轮增量分别为 10 和 4，沿用上轮校准。
- low1、low01 使用各组最慢 1% 和 0.1% 间隔均值的倒数，样本数向上取整。P50、P95、P99 取最近秩。延迟单位毫秒。missed 为 DXGI 合并采样，late_ms 为最晚一条消息相对计划的延误。缺失项写 N/A。
- CPU 是进程占整机比例。GPU 使用该进程最忙引擎，显存为独立显存计数。绘制与上传取视口日志最后一个原生分辨率样本。paint_ms 为载入开始到主动重绘返回，不能等同显示器点亮。静止和单步使用单独的序列，单步统计消息发出至采样带首次变化。静止切片位于风扇区域，其变化只代表局部动画。

## 更多验证

- motion 分别驱动单步、连续右键转向和静止。wiremotion 在同一相机另取 y=656 的静止线框带。仍用相同变化阈值，同时记录相邻哈希变化。picking 每次同步投递左键按下与松开，在四个位置间切换并按 Esc，30 次独立计时写入每个测试目录的 clicks.csv。汇总值不包含像素实际显示等待。
- fixtures 在隔离的 J.A.C.K. 窗口依次切换非主场景的四种模式，保存 1920×1080 截图。该入口只做画面检查，不生成移动成绩。其标签末尾沿用统一目录名中的 30，不代表采样时长。
- render.csv 取自 matrix2.log 的 matrix 行，OpenGL 的纹理传输写 N/A。此处 style 对应 0 带阴影纹理、1 纹理、2 实色、3 线框。phase.csv 比较同一版本启用和禁用空间剔除及材质合批的截图。完整分辨率原图保留在 build_qa/round11/images。
- 历史对照仅放在本机 QA 工作区。before.cmd 从 prior 源码目录构建 priorbuild，保留原桌面源码和旧着色器，只把性能测试入口换成固定相位的绘制。将 GAMS_TURBINE_IMAGES 指向已创建的 priorimages 目录运行 priorbuild/gams_ui_tests.exe 的 ViewPerformance.Round11TurbineMatrix。完成新旧两组采集、运行 analyze.py 后，再执行 python -B benchmarks/round11/pixels.py。pixels.csv 的 skip_top 表示忽略顶部多少行，over1 和 over5 按像素最大通道差严格大于 1 或 5 计数。coverage.csv 的 far 指以一个像素为半径的方形邻域内找不到对应线色。只适用于这张合成图的颜色。
- lifetime.csv 是进程私有字节、句柄和工作集的时间序列。heap.csv 是同一轮 Vulkan 设备堆和纹理计数，来自 lifetime.log。不同计数器不可直接相加。原始失败记录在 red.log、instred.log 和 extraRed.log，回归在 regfinal.log、matrix2.log、editfinal.log 和 lifetime.log。
