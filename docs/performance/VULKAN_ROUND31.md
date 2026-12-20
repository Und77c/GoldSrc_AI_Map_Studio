# 第 31 轮 · Vulkan F5 减少重复顶点上传

2026-12-19。基线是 `8d95164a8c7c8f0520dab058332994400e5768eb` 加工作区原有改动。无暂存差异，已有 49 个修改文件和 17 个未跟踪文件。见本机[初始状态](../../build_qa/round31/initial.txt)和[差异统计](../../build_qa/round31/diff.txt)。在新的 `build_qa/round31` 目录中先构建基线，再增量构建测试版。未打包。

## 原因和改动

`apps/desktop/walk_gpu.cpp` 的 `WalkGpu::faceSpan` 原先把每个三角形的三个顶点都完整写入。六边形、四边形和三角形组成的最小测试共 7 个三角形，旧版每帧传 21 个 60 字节顶点。[旧版用例](../../build_qa/round31/red.log)两次测得 1,260 字节。

在 Vulkan 并行光照队列中，`reserveWalkVertices` 用第一批可见面比较完整展开和按面索引的大小。若索引更省，提交时只计算一次每个面内顶点的属性，按原顺序写入三角形索引。首批决定后，同帧的后续批次保持相同寻址方式。独立的模型、透明叠加和临时世界几何仍按原格式绘制。`apps/desktop/brush_vulkan.cpp` 为动态三角形和静态线框检查不同的缓冲类型，分别统计三角形与线段。几何上传计入索引字节。

新版小样例实测每帧 13 个顶点加 21 个 32 位索引，共 864 字节。颜色、深度、绘制次数与原路径一致。另一个用例交替绘制缓存线框、四边形、纯三角形，检查线框重绘零上传和纯三角形不增加索引。见[定向测试](../../build_qa/round31/focused.log)。

## 实测

Windows x64，MSVC 2022、Qt 6.8.1 Widgets、CMake Ninja Release、GoogleTest 1.15.2。实窗日志确认 MAP 与 F5 均为 Vulkan、RTX 5070、1004×647。三张合成 MAP 和 lagoon.wad 均核对[原始大小和 SHA-256](../../benchmarks/round29/inputs.csv)。视距为 0，关闭限帧、直接呈现、模型和纹理动画。沿用[第 30 轮路线](../../benchmarks/round30/README.md)，眼位 (0, 0, 65)，从 +X 转到 +Y，再在 35° 至 145° 之间转头两遍。每次独立进程，点选后按 Esc，F5 检查 56,000 单位外的标记物。

主表关闭追踪。数值为毫秒，中位数 / P95，后者取升序第 ⌈0.95 × n⌉ 项。计时从设置视角到同步回读结束，点选计到鼠标事件返回。未测显示器实际呈现帧间隔。[逐步记录](../../benchmarks/round31/timings.csv)中 prism1、prism2 是百万面图的两次独立运行，合并原始样本计算。box 和 large 各运行一次。最大图为短路线，P95 即最大值。

| 合成场景 | 每版每遍帧数 | 第一遍旧 → 新 | 第二遍旧 → 新 |
| --- | ---: | --- | --- |
| 393,216 面六面体 | 24 | 23.37 / 34.86 → 22.51 / 33.35 | 22.03 / 26.72 → 20.88 / 26.25 |
| 1,048,576 面柱体 | 48 | 222.41 / 372.17 → 189.10 / 264.56 | 217.08 / 277.04 → 184.99 / 255.14 |
| 8,323,572 面柱体 | 8 | 638.21 / 1016.56 → 577.37 / 793.17 | 659.62 / 716.70 → 537.30 / 588.79 |

| 场景面数 | 每版线框 / 点选样本数 | 线框旧 → 新 | 点选旧 → 新 |
| ---: | ---: | --- | --- |
| 393,216 | 24 / 12 | 1.35 / 1.58 → 1.39 / 1.61 | 2.78 / 14.53 → 2.66 / 14.52 |
| 1,048,576 | 48 / 24 | 1.87 / 2.94 → 1.73 / 2.54 | 1.62 / 4.72 → 1.66 / 4.49 |
| 8,323,572 | 3 / 3 | 5.98 / 7.95 → 6.35 / 9.73 | 8.81 / 18.09 → 6.37 / 23.45 |

最大图线框和点选峰值升高，点选最慢均为第一次。两者只有 3 次采样，且发生在 F5 之前，无法确认变化原因。未证实线框或点选有稳定收益。

另跑百万面图的[短路线追踪](../../benchmarks/round31/trace.csv)。两遍共 16 个视点逐步对齐，提交面数相同，几何上传量中位数从 116,632,350 降到 70,085,220 字节，所有采样帧上传量都下降。正对阵列时提交 273,894 面，161,176,860 → 97,338,024 字节。该首转光照采样仍需 230.48 毫秒，仍有明显卡顿。含追踪组在内，每遍只对首视点取画面哈希，10 对均一致。所有路线均通过远景标记物检查。

按 [HINT 与 VIS 排查方法](../qa/hint-vis.md)核对慢帧，以上输入是未编译的源 MAP，没有 BSP 叶区或 PVS。未修改遮挡、地图、灯光或视距。未验证真实地图、其他显卡、x86、长时间显存变化和游戏内帧率。没有用估算帧率代替重绘时间。

## 复测

[主回归](../../build_qa/round31/regression.xml)通过 192 项，覆盖 MAP、F5、BSP、纹理、透明叠加、点选以及保存旧 OpenGL 设置后的 Vulkan 启动。[实窗日志](../../build_qa/round31/regression.log)记录了设备。首轮未指定 Pick.map，1 项跳过。[独立补测](../../build_qa/round31/extra.xml)指定合成目录后该项通过，另跑 384 帧动画测试通过。共 194 项不同用例通过，无失败。原有禁用计时项未执行。QA 目录未发现 OpenGL 模块，未检查发布包。

在项目根目录的 MSVC 2022 x64 开发环境运行。详见[构建日志](../../build_qa/round31/updated-build.log)。Qt 部署工具提示缺少 `.deps/translations/catalogs.json`，未部署 Qt 翻译。测试目录补入同版 Qt6Test.dll。

```powershell
$qa = "$PWD/build_qa/round31"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:TMP = $env:TEMP = "$qa/tmp"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 8
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:GAMS_BOUNDARY_QA = '1'
& "$qa/gams_ui_tests.exe" '--gtest_filter=Vulkan*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:SoftwareOverlay.*:PointPicking.*:WalkEntities.*:TextureLights.*:Hardware/BrushRendererTest.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.Vulkan*:EditorLayoutTest.PerformancePanelDistanceAndViewportLifecycle:ViewPerformance.*Vulkan*-ViewPerformance.VulkanAnimatedEndurance'
$env:GAMS_TURBINE = "$PWD/build_qa/round12/turbine"
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_CYCLES = '2'
& "$qa/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.PointSamplingMatchesVulkanFixtureWithCulling:ViewPerformance.VulkanAnimatedEndurance'
python -B benchmarks/round31/check.py
```

按[压测步骤](../../benchmarks/round30/README.md)分别设置 `GAMS_STRESS_MAP` 为 `prisms_8192_1048576.map`、`boxes_65536_393216.map` 和 `prisms_65028_8323572.map`，每次使用新的 CSV 路径。最大图和追踪组设 `GAMS_STRESS_SHORT=1`，仅追踪组开启两个 TRACE 开关。本机保留[运行脚本](../../build_qa/round31/compare.ps1)与原始日志，脚本防止覆盖已有数据。复核脚本只读取仓库内保存的两份 CSV。

## 清理和交付

保留[测试版](../../build_qa/round31/gams.exe)、测试程序、运行库、原始日志、测量数据和配置。按[本轮清单](../../build_qa/round31/cleanup.csv)核对路径与重解析点后，删除 400 个编译中间文件、重复构建输出及缓存，按删除前的文件长度共计 522,020,333 字节（497.84 MiB），逐项复核原路径已不存在。系统拒绝删除 `build_qa/round31/tmp/VBCSCompiler` 下的 14 个编译服务缓存文件，暂留 2.30 MiB。清理后无需额外开发库路径，[独立复跑三项均通过](../../build_qa/round31/standalone.log)，与主回归重叠。
