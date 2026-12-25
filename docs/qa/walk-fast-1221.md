# F5 普通静态地图进入耗时 · 2026-12-21

[测试版（已清理）](refine-1224.md#archive-walk-fast-1221) · [汇总数据](../../build_qa/walk-fast-1221/summary.csv) · [专项测试](../../build_qa/walk-fast-1221/check2.log)

## 实测

[工作区基线](../../build_qa/walk-fast-1221/baseline.txt)为 56a1d5b 加 74 项未暂存改动、46 项未跟踪文件，暂存为空。先核对 Git 状态与差异。Windows x64、MSVC 19.44、Qt 6 Widgets、C++20、Ninja Release。日志确认 NVIDIA GeForce RTX 5070 使用 Vulkan，线框视口 500 × 322，F5 视口 1004 × 647。

ViewPerformance.TerrainMotion 每次重新生成 35,881 个固体和一个出生点。从线框旋转切到纹理模式，视角设到 (-5920, 0, 64)，水平朝 +X，视场角 85 度，调用 qWait(200) 后测 F5。前后各独立运行 3 次。enter 包含按键和处理排队的 Qt UpdateRequest，不含之后的 250 毫秒等待。key 是其中的按键处理时间。以下均为毫秒，中位数取居中值或两者均值，P95 取升序第 ⌈0.95 × 样本数⌉ 个。进入仅 3 次，另列全部结果。

| 操作 | 前后样本数 | 前中位数 | 后中位数 | 前 P95 | 后 P95 |
| --- | --- | --- | --- | --- | --- |
| F5 进入 | 3 / 3 | 366.64 | 38.24 | 373.15 | 38.80 |
| 其中按键处理 | 3 / 3 | 59.62 | 12.02 | 60.17 | 12.16 |
| W 行走绘制间隔 | 1197 / 1197 | 10.01 | 10.00 | 10.94 | 10.92 |
| V 后 W 飞行绘制间隔 | 1199 / 1198 | 10.01 | 10.01 | 10.90 | 10.93 |
| 进入前线框点选调用 | 144 / 144 | 1.11 | 1.11 | 1.38 | 1.40 |

三次进入分别从 366.642、373.153、365.921 变为 36.432、38.8005、38.2363。按中位数计算缩短 89.6%。三次首帧几何上传均从 3,966,720 字节降至 0。每轮还验证了 600 次模拟步进和实际位移。优化后移动期间行走间隔最大 11.89 毫秒，飞行最大 11.15 毫秒，未记录重复位置。进入耗时仍超过 60 Hz 一帧的 16.67 毫秒。

另各跑一次 Vulkan 合成模式，在行走初始视点取 QWidget 画面，SHA-256 同为 `56f1aedf9a73647cefe9028330537811af40d5b39c297e4cef67a5faf32af7fd`。合成模式不计入直接呈现计时。原始数据见[before1](../../build_qa/walk-fast-1221/before1.csv)（[日志](../../build_qa/walk-fast-1221/before1.log)）、[before2](../../build_qa/walk-fast-1221/before2.csv)（[日志](../../build_qa/walk-fast-1221/before2.log)）、[before3](../../build_qa/walk-fast-1221/before3.csv)（[日志](../../build_qa/walk-fast-1221/before3.log)）、[after1](../../build_qa/walk-fast-1221/after1.csv)（[日志](../../build_qa/walk-fast-1221/after1.log)）、[after2](../../build_qa/walk-fast-1221/after2.csv)（[日志](../../build_qa/walk-fast-1221/after2.log)）、[after3](../../build_qa/walk-fast-1221/after3.csv)（[日志](../../build_qa/walk-fast-1221/after3.log)）、[before-image](../../build_qa/walk-fast-1221/before-image.csv)（[日志](../../build_qa/walk-fast-1221/before-image.log)）、[after-image](../../build_qa/walk-fast-1221/after-image.csv)（[日志](../../build_qa/walk-fast-1221/after-image.log)）。

## 原因与验证

- WalkEntities 原来逐个收集固体、过滤水和工具面，再建立新列表。MapViewport 切换隐藏组和大场景缓存策略还会触发重新准备几何。[改动前诊断](../../build_qa/walk-fast-1221/trace-old.log)和[修改中诊断](../../build_qa/walk-fast-1221/diagnostic.log)仅用来定位，前者与编译重叠，均未纳入对比。
- 只有确认全部固体属于同一 worldspawn 且无特殊面，才共享编辑器列表。F5 仍独立构建碰撞分组和处理点实体。固定且无表面照明时才尝试复用编辑器的未过滤几何。保留 Vulkan 对材质和缓存开关等条件的检查。
- [修改前新增测试](../../build_qa/walk-fast-1221/red.log)在进入和移动后均检测到多余副本。[首轮专项](../../build_qa/walk-fast-1221/check1.log)还发现旧薄墙样例中 1,024 个无面的边界框被过滤，[之前的测试版同样失败](../../build_qa/walk-fast-1221/old-wall.log)。改用有完整面的远处薄墙，保留原有数量、位置、速度、落地和蹲起断言，双向各对照 180 步。最终 12 项通过，覆盖门、水、梯子、工具面、普通墙体、静态缓存开关和旧 OpenGL 偏好下的 Vulkan 启动。测试目录未检出 OpenGL 模块。

## 复现

在 VS 2022 x64 开发环境使用独立测试目录。[配置](../../build_qa/walk-fast-1221/config.log)、[基线构建](../../build_qa/walk-fast-1221/bench-build.log)、[最终构建](../../build_qa/walk-fast-1221/final-build.log)。首次构建并发 8，后续并发 5。前测仅添加计时和样例，后测使用修改后的代码。诊断另设 GAMS_PRESENT_TRACE=1，旧版诊断同时开启 GAMS_LOAD_TRACE=1。

```powershell
$b = 'build_qa/walk-fast-1221'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 5 --target gams_ui_tests gams
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:QT_SCALE_FACTOR = '1'
$env:GAMS_VIEW_TRACE = '1'
$env:GAMS_BENCH_DIRECT = '1'
& "$b/gams_ui_tests.exe" '--gtest_filter=WalkEntities.PlainWorld*:WalkEntities.WalkThroughHelpersAndBuyZoneToTriggerDoorButNotThroughClip:WalkEntities.LadderFlushWithSolidAcceptsContactAndMixedNoClipRemainsVisible:WalkEntities.FullStepAcrossThinWallsMatchesNearestIndividualContact:WalkEntities.LargeSessionMatchesLinearSweepsAcrossThinWallsAndStanceChanges:WalkEntities.DistantBrushesPreserveTheLocalWalkingRoute:WalkEntities.WaterDepthDivingPitchBuoyancyAndClip:WalkEntities.F5OpensWithEOrTouchAndWalksThroughWithoutBuild:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.TexturedWalkReusesWorldAndHonoursCacheSwitch:EditorLayoutTest.WalkHidesToolWallsWithoutChangingTheEditorOrCollision'
$run = [guid]::NewGuid().ToString()
foreach ($n in 1,2,3,'image') {
    if ($n -eq 'image') { $env:GAMS_BENCH_DIRECT = '0' }
    $env:GAMS_TERRAIN_CSV = "$pwd/$b/$run-$n.csv"
    & "$b/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.TerrainMotion' *> "$b/$run-$n.log"
}
```

## 估算和未验证项

未估算其他地图或硬件的收益。以上时间截止到应用处理重绘请求，未测显示器实际出图时间。首次从线框直接进入、纹理未就绪、含刷实体、动态门、特殊面或照明的地图没有同条件前后计时。仅测合成样例，未测试真实地图、游戏、x86 或完整回归，未打包或发布。

## 清理和独立启动

保留本次测试版、Qt6Test.dll 等依赖和报告引用的测量文件。按[清单](../../build_qa/walk-fast-1221/cleanup.txt)逐个核对路径、重解析点、大小和删除结果，移除 459 个构建中间文件、静态库及缓存，实测删除文件合计 559,871,968 字节（533.94 MiB）。临时目录剩余 0 个文件。清理后在普通 PowerShell 中执行 [gams.exe --smoke-test](../../build_qa/walk-fast-1221/smoke.log)，退出码为 0。[独立复测](../../build_qa/walk-fast-1221/post-clean.log)共享墙体、高速薄墙和缓存开关，3 项通过。
