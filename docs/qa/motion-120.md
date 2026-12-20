# 最高负载综合场景连续移动 120 圈

## 实测结论

同一张地图、同一路线、相同动画进度和回读条件下，平均帧率提升 **7.70%**，超过 1/60 秒的帧由 23 减至 2，减少 **91.30%**。新版最后 60 圈连续 10,800 帧全部按时完成。全程仍有两次单帧超时，尚未实现全程每帧均超过 60 FPS。

| 每版 21,600 帧 | 本轮优化前 | 本轮优化后 |
| --- | ---: | ---: |
| 平均 FPS | 84.28 | 90.78 |
| 单圈平均 FPS 范围 | 77.01–89.18 | 86.03–93.83 |
| 任意连续 60 帧的最低平均 FPS | 65.22 | 81.36 |
| 帧时中位数 / ms | 11.884 | 11.107 |
| P95 / ms | 13.513 | 12.485 |
| P99 / ms | 14.576 | 13.207 |
| P99.9 / ms | 16.804 | 14.426 |
| 最慢一帧 / ms | 46.200 | 17.288 |
| 最慢一帧折算 FPS | 21.64 | 57.84 |
| 超过 1/60 秒的帧数 | 23 | 2 |
| 超过 1/30 秒的帧数 | 4 | 0 |
| 按时完成占比 | 99.8935% | 99.9907% |
| 最长连续超时 / 帧 | 6 | 1 |
| 无超时圈数 | 109 / 120 | 118 / 120 |
| 累计帧计时 / 秒 | 256.28 | 237.95 |
| GoogleTest 全程 / 秒 | 290.74 | 268.39 |

[旧版日志](../../build_qa/motion6-1220/baseFleet16.log)和[新版日志](../../build_qa/motion6-1220/optFleet16.log)均确认使用 Vulkan 和 RTX 5070。保留[旧版逐帧](../../build_qa/motion6-1220/baseFleet16/frames.csv)、[新版逐帧](../../build_qa/motion6-1220/optFleet16/frames.csv)、[总体统计](../../build_qa/motion6-1220/totals.csv)、[逐圈统计](../../build_qa/motion6-1220/laps.csv)及[连续帧统计](../../build_qa/motion6-1220/details.log)。本轮每版 120 圈，上轮仅 60 圈，因此正式对比使用本轮重测的基线。

## 复查上轮 6 帧

[相同步号与视点统计](../../build_qa/motion6-1220/prior_six.csv)如下。圈内视点为总步号对 180 取余。前两列时间是上轮异常值和本轮重测值，后两列最慢值覆盖该视角在各自进程的 120 次经过。单位均为毫秒。

| 步号，从 0 开始 | 上轮 | 本轮旧版 | 本轮新版 | 旧版同视点最慢 | 新版同视点最慢 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 76 | 18.45 | 12.51 | 12.78 | 15.09 | 14.54 |
| 82 | 17.72 | 12.81 | 11.76 | 15.24 | 13.80 |
| 248 | 17.25 | 12.23 | 12.01 | 14.94 | 14.95 |
| 2958 | 17.30 | 12.75 | 11.14 | 15.12 | 14.23 |
| 5388 | 18.18 | 11.68 | 10.79 | 13.79 | 13.20 |
| 7453 | 17.25 | 13.25 | 11.76 | 15.43 | 13.85 |

六个视点各 120 次，旧版和新版分别 720 帧都达标，P95 从 14.09 降至 13.04 ms。上轮 6 帧的异常在本轮旧版也没有复现，无法证明已经逐一消除其原因。

## 本轮超时情况

按[掉帧视点排查方法](hint-vis.md)保存[位置、方向和计时](../../build_qa/motion6-1220/slow.csv)，按[同视点](../../build_qa/motion6-1220/views.csv)比较各阶段相对中位数的[耗时增量](../../build_qa/motion6-1220/outliers.csv)。测试使用未编译的合成 MAP，缺少 BSP 叶片和 PVS，没有依据在此场景加入 HINT，保留原遮挡和几何。

- 旧版第 5 圈第 779 至 784 步连续超时，最慢 46.20 ms，其中帧结束等待及回读占 35.88 ms。新版这 6 步最慢 11.83 ms。如此长的停顿未稳定复现，不能把极值改善全部归因于代码改动。
- 新版第 45 圈第 7991 步用时 16.6858 ms，超出约 0.019 ms。相对同视角中位数，命令记录增加 0.545 ms，扣除命令记录和帧结束后的其他工作增加 3.903 ms。
- 新版第 50 圈第 8826 步用时 17.2884 ms，超出约 0.622 ms。命令记录增加 2.974 ms，其他工作增加 2.580 ms。两个异常视点的另 119 次经过全部达标。两帧均未上传纹理，回读和帧结束时间均低于相应视角的中位数。尚无法将等待时间进一步归因到驱动或线程调度。
- [分段计时](../../build_qa/motion6-1220/parts.csv)显示帧结束及回读中位数 5.348 → 4.737 ms，其他工作 4.924 → 4.625 ms，命令记录略增至 1.654 ms，原为 1.556 ms。各段中位数不可直接相加。后 60 圈平均 90.77 FPS，最慢 16.39 ms。

[逐帧校验](../../build_qa/motion6-1220/results.log)及[进一步对照](../../build_qa/motion6-1220/compare.log)通过。两版 21,600 对帧的画面摘要、绘制次数、可见模型数、三角形数、模型和场景提交字节、回读字节逐一一致。峰值 23,143,139 个三角形，绘制次数中位数 487。前 10,800 帧还核对了上轮画面摘要和几何工作量。首圈后两版均无纹理上传，纹理缓存为 102,716,612 字节，未测进程总内存长期变化。

## 实现与短测

- 针对回读延迟，离屏纯色彩回读在设备允许、大小为 4 至 32 MiB 时复用一个 Vulkan 传输缓冲。恢复 Qt 跟踪的图像布局，在 GPU 确认完成后拷贝当前帧，不跨帧延后回读。旧图仍被引用时另建 Qt 图像。点选、深度、设备不支持或资源分配失败时仍可采用 QRhi 路径。直接呈现不经过该回读路径。
- 未改变的普通世界地形先检查视野和裁切范围，满足条件的面直接提交索引。跨越裁切面的几何、动态物体和改动过的面继续逐面处理。精灵投影线程提前计算图集采样器位置，每个精灵的绘制范围和透明顺序不变。
- 在支持 SSE2 的构建上，同时判断单个模型包围盒的四个侧面。保留近远面和浮点容差。其他构建沿用原先的六平面判断。

[第一阶段短测](../../build_qa/motion6-1220/trials.log)完成 900 帧，平均 88.61 FPS，最慢 15.82 ms。[第二阶段](../../build_qa/motion6-1220/modeltrial.log)加入模型裁切优化，900 帧平均 89.89 FPS，最慢 14.81 ms。两次均未超时。两份短测都按相同步号核对了基线画面和工作量。

另外分别开启跟踪跑一圈，正式长测关闭跟踪。对照[第一阶段跟踪](../../build_qa/motion6-1220/profile.log)与[最终阶段跟踪](../../build_qa/motion6-1220/modelprofile.log)，从基线到最终版，地形及笔刷阶段中位数从 3.28 降至 1.73 ms，模型函数用时从 2.87 降至 2.34 ms。地形结束后等待模型准备的时间从 0.20 变为 1.22 ms。工作线程有重叠，这些数字不能相加。最终版[跟踪原文](../../build_qa/motion6-1220/traceModelFleet16.log)中的 189 个记录含预热，均使用了新回读路径。

## 场景和计时

2026-12-20，Windows x64、Ryzen 5 5600X、RTX 5070，MSVC 2022、CMake Ninja Release、Qt 6.8.1。以 8d95164a8c7c8f0520dab058332994400e5768eb 和[已有工作区](../../build_qa/motion6-1220/initial.txt)为起点，无暂存，已有 80 项跟踪文件改动、51 项未跟踪记录。[初始差异统计](../../build_qa/motion6-1220/diff.txt)与上轮交付一致，保留[改动前相关源码](../../build_qa/motion6-1220/original)。基线使用[上轮最终测试程序](../../build_qa/motion5-1220/gams_ui_tests.exe)，运行前已核对 SHA-256 为 `6f60151f807d4fb0bfbb13a05cd439844af206b502310f5886e47ae753744319`。保留[新版测试程序](../../build_qa/motion6-1220/gams_ui_tests.exe)、[桌面测试版](../../build_qa/motion6-1220/gams.exe)、[构建命令](../../build_qa/motion6-1220/build.cmd)、[首次构建日志](../../build_qa/motion6-1220/build.log)和[最终构建日志](../../build_qa/motion6-1220/finalbuild.log)。Qt 部署提示缺少 .deps/translations/catalogs.json，未核验 Qt 自带翻译。

重新生成与[上一轮长测](motion-endurance.md)相同的 fleet16384.map，按[文件清单](../../build_qa/motion6-1220/scene.csv)逐个核对 83 份文件的 SHA-256。地图含 38,968 个固体，16,384 个动态 MDL 和 16,384 个动态 SPR，16 列三节火车、16 部电梯、16 对重合闪烁板、16 块循环箭头牌和动态水面。保留原有过滤、工具透明、纹理批处理、大缓存、32,768 地图视距和不限距离的模型，未启用整图静态缓存。

Vulkan 1920 × 1080。每版一个进程连续走 120 圈，先旧版后新版，计时期间无编译或并行压测。每圈 180 帧，t 为圈内步号乘 2 度。位置为 (−16 + 40 sin t, 32 sin 2t, 64 + 8 sin t)，水平角 12 sin t，俯仰角 4 sin 2t。镜头循环，模型、精灵动画连续按每步 1/30 秒推进，纹理和闪烁每三步更新一次。每版对应 720 秒模拟动画，实际渲染不限速。计时从移动更新开始，覆盖绘制和每帧 8,294,400 字节同步回读。加载、预热、摘要和写盘计入测试总时长，同时单独统计纯帧时间。

平均 FPS 用帧数除以累计帧时间秒数。百分位使用升序向上取整位置，逐帧超时判断为整数纳秒数乘 60 大于 10 亿。连续 60 帧用逐帧滑动窗口计算。两版各做一次正式长测，极值和超时次数会受运行环境影响。未测游戏、实际显示器呈现、其他硬件或 32 位构建，未打包。

## 复现

在仓库根目录使用[本轮测试驱动](../../build_qa/motion6-1220/long.py)，新建空的复测目录。前 10,800 帧对照还需要保留[上轮逐帧文件](../../build_qa/motion5-1220/optFleet16/frames.csv)。

```powershell
$src = "$PWD/build_qa/motion6-1220"
$qa = "$PWD/build_qa/motion6-repeat"
New-Item -ItemType Directory "$qa/tmp" -ErrorAction Stop
Copy-Item "$src/long.py","$src/details.py","$src/compare.py","$src/gams_ui_tests.exe" -Destination $qa
Copy-Item "$PWD/build_qa/motion5-1220/gams_ui_tests.exe" "$qa/before.exe"
python -B tools/performance/animated_world.py "$qa/scene" --fleet
python -B "$qa/long.py" run baseFleet16 120
python -B "$qa/long.py" run optFleet16 120
python -B "$qa/long.py" check baseFleet16 optFleet16
python -B "$qa/details.py"
python -B "$qa/compare.py"
```

## 回归记录

[最终定向测试](../../build_qa/motion6-1220/modeltest.log) 15 项通过。新增回读测试会保留旧图，切换分辨率和点选，销毁渲染器后再检查画面。模型裁切使用 83,520 组随机及边界样例与六平面判断逐一对照。相关测试还覆盖工具透明、重合面、动画姿势、模型点选 ID 及旧版 OpenGL 设置不改变主视口 Vulkan。

[首次相关回归](../../build_qa/motion6-1220/regression.log) 169/170 通过。F5 双门测试 `WalkEntities.F5ManagerOpensTwoDoorsInSequenceFromButtonOrTrigger` 在 walk_entities.cpp 第 3206 行等待 X 超过 24，3.5 秒内未达到，实际 X 为 −18.86。使用同一过滤条件分别单独跑三次，[新版](../../build_qa/motion6-1220/newDoors.log) 3/3 通过，[旧版](../../build_qa/motion6-1220/oldDoors.log) 2/3 通过。旧版超时在第 3212 行等待 X 超过 88，检查点与新版首次失败不同。两版均观察到该测试偶发超时，尚未确认根因，没有放宽时间限制或改动 F5 逻辑。[第二次完整回归](../../build_qa/motion6-1220/retrySuite.log)仍为 169/170 通过，双门通过，三门 `WalkEntities.F5RelayStartsSecondManagerAndWalkerPassesThreeDoorsWithoutUse` 在第 3206 行超时，X 为 −20.03。三门单独重复，[旧版](../../build_qa/motion6-1220/oldTriple.log)与[新版](../../build_qa/motion6-1220/newTriple.log)均为 2/3 通过。两版首轮均在同一行以 X = −20.03125 超时，后两次通过。最小复现由 [F5 测试源码](../../tests/integration/walk_entities.cpp)在内存中创建合成房间。保留首次和复测记录，不能判定所有 F5 用例稳定通过。单独执行的[渲染相关专项](../../build_qa/motion6-1220/render.log) 69/69 通过。 4 项禁用测试未执行，未做全库回归。

另在 8,192 个 MDL、32,768 个 SPR 的合成点选场景，各运行 384 帧。[旧版](../../build_qa/motion6-1220/oldEndurance.log)与首次回归的 12 个画面摘要及点选结果一致。[每版 32 次点选](../../build_qa/motion6-1220/verify.log)中位耗时 1.856 → 1.975 ms，P95 为 2.333 → 2.587 ms。首次对照略慢，单次测量不足以确认是否存在稳定退化。[第二次回归](../../build_qa/motion6-1220/repeatPicks.log)的画面和点选结果同样一致，新版点选中位数 1.900 ms，P95 为 2.162 ms。 此项场景不同，不能代表综合场景的点选延迟。[逐像素校验](../../build_qa/motion6-1220/exact.log)通过，192 帧开启和关闭纹理批处理的画面完全一致。

在已设置 Qt 运行目录的 Windows 环境，回归使用以下命令。

```powershell
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_CYCLES = '2'
$env:GAMS_TURBINE = "$PWD/build_qa/round12/turbine"
$env:GAMS_BOUNDARY_QA = '1'
& "$qa/before.exe" '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'
& "$src/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:ViewPerformance.*Vulkan*:ViewPerformance.*Marker*:ViewPerformance.PointSampling*:VulkanPreview.*:VulkanCoplanar.*:VulkanMixedOverlap.*:VulkanToolTransparency.*:VulkanFaceSelection.*:PointPicking.*:WalkEntities.*:SoftwareOverlay.*-ViewPerformance.VulkanAnimatedWorldRoute'
& "$qa/before.exe" '--gtest_filter=WalkEntities.F5ManagerOpensTwoDoorsInSequenceFromButtonOrTrigger' '--gtest_repeat=3'
& "$src/gams_ui_tests.exe" '--gtest_filter=WalkEntities.F5ManagerOpensTwoDoorsInSequenceFromButtonOrTrigger' '--gtest_repeat=3'
& "$qa/before.exe" '--gtest_filter=WalkEntities.F5RelayStartsSecondManagerAndWalkerPassesThreeDoorsWithoutUse' '--gtest_repeat=3'
& "$src/gams_ui_tests.exe" '--gtest_filter=WalkEntities.F5RelayStartsSecondManagerAndWalkerPassesThreeDoorsWithoutUse' '--gtest_repeat=3'
& "$src/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:ViewPerformance.*Vulkan*:ViewPerformance.*Marker*:ViewPerformance.PointSampling*:VulkanPreview.*:VulkanCoplanar.*:VulkanMixedOverlap.*:VulkanToolTransparency.*:VulkanFaceSelection.*:PointPicking.*:SoftwareOverlay.*-ViewPerformance.VulkanAnimatedWorldRoute'
$env:GAMS_ENDURANCE_EXACT = '1'
$env:GAMS_ENDURANCE_CYCLES = '1'
& "$src/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'
```

## 清理与复核

按[清单](../../build_qa/motion6-1220/manifest.csv)核对本轮独立工作区和文件路径，移除 458 个编译、临时与重复程序文件、83 份可重建的合成场景文件、35 张已有相同 SHA-256 副本的截图。[576 项均已移除](../../build_qa/motion6-1220/cleanup-final.csv)，按删除前文件大小合计 871,655,422 字节（831.28 MiB）。保留[截图索引](../../build_qa/motion6-1220/captures.csv)、[原图](../../build_qa/train-1220/optFleet16)、测试程序、失败日志和测量数据。清理后再次核对逐帧记录、点选、截图及可执行文件，见[复核日志](../../build_qa/motion6-1220/recheck.log)。
