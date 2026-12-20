# Vulkan 最高负载长时间移动压测

## 实测结果

同一张合成地图连续移动 60 圈，新版平均帧率提高 **23.68%**，超时帧减少 **99.03%**。仍有 6 个单帧超过 1/60 秒，最长 18.45 ms，约合 54.21 FPS。未达到每一帧都在预算内的目标。两版各运行一次，不能据此推断未来每次运行都能得到相同的极值。

| 每版 10,800 帧 | 本轮优化前 | 本轮优化后 |
| --- | ---: | ---: |
| 平均 FPS | 67.41 | 83.38 |
| 帧时中位数 / ms | 14.85 | 11.97 |
| P95 / ms | 16.77 | 13.87 |
| P99 / ms | 18.05 | 14.87 |
| P99.9 / ms | 20.37 | 16.23 |
| 最慢帧 / ms | 25.00 | 18.45 |
| 超过 1/60 秒 | 620 | 6 |
| 按时完成占比 | 94.2593% | 99.9444% |
| 最长连续超时 / 帧 | 13 | 1 |
| 全程按时完成的圈数 | 2 / 60 | 55 / 60 |
| 任意连续 60 帧的最低平均 FPS | 58.46 | 72.95 |
| 累计帧计时 / 秒 | 160.21 | 129.54 |
| GoogleTest 全程 / 秒 | 181.16 | 150.38 |

[旧版日志](../../build_qa/motion5-1220/baseFleet16.log)和[新版日志](../../build_qa/motion5-1220/optFleet16.log)均确认使用 Vulkan。保留[旧版逐帧](../../build_qa/motion5-1220/baseFleet16/frames.csv)、[新版逐帧](../../build_qa/motion5-1220/optFleet16/frames.csv)、[汇总](../../build_qa/motion5-1220/totals.csv)、[每圈数据](../../build_qa/motion5-1220/laps.csv)和[连续超时统计](../../build_qa/motion5-1220/details.log)。日志里的 `1s windows` 按连续 60 帧滑动计算，时间长度随帧率变化。新版后 30 圈平均 83.78 FPS，5,400 帧中只有 1 帧超时。

## 偶发掉帧排查

按[视点排查方法](hint-vis.md)记录[所有超时帧的坐标和方向](../../build_qa/motion5-1220/slow.csv)，对比[同一路线每个视点的 60 次经过](../../build_qa/motion5-1220/views.csv)。旧版视点 2、88 分别超时 23、19 次，新版两处均为 0 次。当前为 MAP 视口，未编译 BSP，没有叶片或 PVS 数据可用于 HINT 切分。保持原地图和遮挡条件。

| 新版总步号，从 0 开始 | 圈 | 视点 | 总耗时 / ms | 命令记录 / ms | 帧结束及回读 / ms |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 76 | 1 | 76 | 18.45 | 6.32 | 5.89 |
| 82 | 1 | 82 | 17.72 | 6.27 | 5.52 |
| 248 | 2 | 68 | 17.25 | 1.67 | 10.69 |
| 2958 | 17 | 78 | 17.30 | 1.73 | 9.32 |
| 5388 | 30 | 168 | 18.18 | 2.70 | 7.13 |
| 7453 | 42 | 73 | 17.25 | 2.52 | 6.02 |

6 帧均无纹理上传，各自的视点另外 59 次都在时限内。首圈两帧主要慢在命令记录，第 248、2958 步帧结束等待时间偏长，另两帧有多个环节变慢。此计时包含 CPU 等待，无法单独认定显卡或系统调度是根因。两版的纹理缓存首圈后都稳定在 102,716,612 字节，未测进程总内存长期变化。

## 改动与核对

- 在地形、动态 MDL 更新期间并行计算 SPR 投影和排序。只对已缓存且符合条件的精灵提前生成绘制数据，主线程按深度穿插工具面。等深时保留工具面优先和原始精灵顺序，缺少贴图时使用原提交路径。
- 图集按纹理编号固定绑定次序，减少镜头转向引起的重复组合。动态实例、流式顶点和地形索引使用当前帧可写缓冲，保留静态网格和局部姿势更新路径。长段模型重排后交换缓冲，减少复制。
- [正式分段计时](../../build_qa/motion5-1220/parts.csv)中，命令记录中位数由 2.38 降到 1.62 ms，结束帧由 5.59 降到 5.42 ms，其余工作由 6.83 降到 4.90 ms。各段中位数不能直接相加。两版绘制次数中位数都是 487，峰值均为 23,143,139 个三角形。
- [短测](../../build_qa/motion5-1220/trials.log)中第一阶段 540 帧有 7 帧超时，加入精灵绘制数据预处理后 540 帧全部按时完成。长测发现短测遗漏的偶发情况。另保留[第一阶段跟踪](../../build_qa/motion5-1220/traceTrialFleet16.log)、[第二阶段跟踪](../../build_qa/motion5-1220/traceStageFleet16.log)和[跟踪汇总](../../build_qa/motion5-1220/profile.log)。其中 traceOld 使用先前已有的测试程序，仅供定位，正式对比用本轮重新构建的基线。
- [逐帧核对](../../build_qa/motion5-1220/results.log)通过。10,800 对画面摘要、可见数、三角形数、世界和模型上传字节、回读字节均相同。首圈还与上一轮的 180 帧核对一致。未降分辨率、删减动态物体或跳过慢帧。

## 条件与复测

2026-12-20，Windows x64，Ryzen 5 5600X、RTX 5070，MSVC 2022、Qt 6.8.1、CMake Ninja Release。沿用[上一轮](motion-60.md)的 fleet16384.map，全部[83 个场景文件](../../build_qa/motion5-1220/scene.csv)的 SHA-256 与上次相同。地图包含 38,968 个固体、16,384 个动态 MDL、16,384 个动态 SPR、16 列三节火车、16 部电梯、16 对重合闪烁板、16 块循环箭头牌和动态水面。保留过滤、大缓存、纹理批处理和工具透明。整图静态缓存关闭，模型不限视距，地图视距 32,768。

本轮开始时提交为 8d95164a8c7c8f0520dab058332994400e5768eb。[初始状态](../../build_qa/motion5-1220/initial.txt)有 80 项修改和 50 项未跟踪记录，无暂存。保留[原始差异统计](../../build_qa/motion5-1220/diff.txt)、[本次修改前源码](../../build_qa/motion5-1220/original)。两版均在本轮独立 QA 目录构建，基线包括已有工作区改动和相同的长测计时代码。见[构建参数](../../build_qa/motion5-1220/build.cmd)、[基线构建](../../build_qa/motion5-1220/build.log)、[最终构建](../../build_qa/motion5-1220/finalbuild.log)。Qt 部署提示缺少 .deps/translations/catalogs.json，未核验 Qt 自带翻译。未打包、未启动游戏、未改动真实地图。

两版分别以一个独立进程跑完 60 圈，每圈 180 帧，实测 Vulkan 1920 × 1080。先跑旧版再跑新版，编译和其他测试均在计时段之外。镜头角度 t = 2° × (总步号 mod 180)，眼位 (−16 + 40 sin t, 32 sin 2t, 64 + 8 sin t)，偏航 12 sin t 度，俯仰 4 sin 2t 度。火车和电梯按原脚本移动，每一步的模拟时间推进 1/30 秒，60 圈对应 360 秒动画时间。每帧包含运动更新、渲染及同步回读 8,294,400 字节。计时排除加载、预热、摘要和写文件。平均 FPS 是帧数除以累计实测秒数，百分位取升序向上取整位置。以 1/60 秒为预算，逐帧用整数纳秒乘 60 与 10 亿比较。未测真实游戏、显示器实际呈现或不同显卡。

保留带多圈入口的[基线程序](../../build_qa/motion5-1220/before.exe)、[新版测试程序](../../build_qa/motion5-1220/gams_ui_tests.exe)和[主程序](../../build_qa/motion5-1220/gams.exe)。以下命令从仓库根目录在新目录复测。运行和比对采用[同一驱动](../../build_qa/motion5-1220/long.py)。核对第一圈需要保留上轮的 optFleet16/frames.csv。

```powershell
$src = "$PWD/build_qa/motion5-1220"
$qa = "$PWD/build_qa/motion5-repeat"
New-Item -ItemType Directory "$qa/tmp" -ErrorAction Stop
Copy-Item "$src/long.py","$src/before.exe","$src/gams_ui_tests.exe" -Destination $qa
python -B tools/performance/animated_world.py "$qa/scene" --fleet
python -B "$qa/long.py" run baseFleet16 60
python -B "$qa/long.py" run optFleet16 60
python -B "$qa/long.py" check baseFleet16 optFleet16
```

## 回归与覆盖范围

[定向测试](../../build_qa/motion5-1220/finaltest.log) 10 项通过，包括新增的图集多页正反向切换和地形工具面等深混合测试。[相关回归](../../build_qa/motion5-1220/regression.log) 168 项通过，含上述测试、旧 OpenGL 设置不影响主视口 Vulkan、点选、重合面、工具透明和 F5 动态实体。4 项禁用测试未运行，未做全库回归。

独立的 8,192 MDL 和 32,768 SPR 合成场景各跑 384 帧。[旧版](../../build_qa/motion5-1220/oldEndurance.log)与新版的 12 个画面摘要及点选结果一致。[点选对照](../../build_qa/motion5-1220/verify.log)每版 32 次，中位数 1.848 → 1.889 ms，P95 为 2.357 → 2.408 ms。实测略慢，样本不足以判断是否为稳定差异。另用[逐像素测试](../../build_qa/motion5-1220/exact.log)对比新版开关纹理批处理，192 帧画面一致。该场景的点选耗时不能代表最高负载地图。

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
& "$src/before.exe" '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'
& "$src/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:ViewPerformance.*Vulkan*:ViewPerformance.*Marker*:ViewPerformance.PointSampling*:VulkanPreview.*:VulkanCoplanar.*:VulkanMixedOverlap.*:VulkanToolTransparency.*:VulkanFaceSelection.*:PointPicking.*:WalkEntities.*:SoftwareOverlay.*-ViewPerformance.VulkanAnimatedWorldRoute'
$env:GAMS_ENDURANCE_EXACT = '1'
$env:GAMS_ENDURANCE_CYCLES = '1'
& "$src/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'
```

## 清理和复核

按[本轮文件清单](../../build_qa/motion5-1220/manifest.csv)逐项核验后，移除 460 个构建与临时文件、83 个可再生成的场景文件和 40 张有相同 SHA-256 副本的截图。按删除前文件长度合计 861,881,431 字节（821.95 MiB），[583 项全部清理成功](../../build_qa/motion5-1220/cleanup-final.csv)。保留[截图索引](../../build_qa/motion5-1220/captures.csv)指向[原图](../../build_qa/train-1220/optFleet16)，保留 22.25 MiB 基线测试程序以便复测连续多圈。清理后重新核对逐帧结果、点选、截图和三个程序的摘要，详见[复核记录](../../build_qa/motion5-1220/recheck.log)。
