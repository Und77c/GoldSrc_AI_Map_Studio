# 超大选区顶点对齐移动专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-align-speed-1221) · [实时范围](../../build_qa/align-speed-1221/after-23.png) · [停稳后的轮廓](../../build_qa/align-speed-1221/verify-23-detail.png) · [分项统计](../../build_qa/align-speed-1221/summary.csv) · [原始日志及截图目录](../../build_qa/align-speed-1221/)

## 实测结论

原版在切换目标顶点时出现明显卡顿。最多 105,881 块固体，鼠标事件返回时间中位数为 2.02 毫秒，连同四视图重绘为 7,522.46 毫秒。新版先按每块固体的范围显示移动位置，相同操作中位数为 6.23 毫秒。保持目标不动后后台补齐实际多边形。这两种首帧精度不同，不能把首帧时间当作全部细节绘制完成的时间。

各档优化前后分别连续切换 12 次。表中单位为毫秒，P95 取升序第 ⌈0.95×样本数⌉ 项，12 个样本的 P95 等于最大值。中位数取中间两项的平均。最后一列是开启跟踪后另外测量的一次四视图全部补齐时间，包含等待 80 毫秒和事件处理。

| 选中固体 | 原版中位数 | 原版 P95 | 新版中位数 | 新版 P95 | 新版停稳后细节 | 证据 |
|---:|---:|---:|---:|---:|---:|---|
| 1,841 | 240.98 | 276.89 | 2.65 | 3.77 | 199 | [前](../../build_qa/align-speed-1221/before-4.csv) · [后](../../build_qa/align-speed-1221/after-4.csv) · [细节](../../build_qa/align-speed-1221/verify-4.log) |
| 35,881 | 2,811.88 | 2,841.39 | 3.87 | 4.52 | 809 | [前](../../build_qa/align-speed-1221/before-12.csv) · [后](../../build_qa/align-speed-1221/after-12.csv) · [细节](../../build_qa/align-speed-1221/verify-12.log) |
| 105,881 | 7,522.46 | 7,564.36 | 6.23 | 7.18 | 2,031 | [前](../../build_qa/align-speed-1221/before-23.csv) · [后](../../build_qa/align-speed-1221/after-23.csv) · [细节](../../build_qa/align-speed-1221/verify-23.log) |

- 105,881 块时，启动工具并重绘从 807.23 降至 9.45 毫秒，起点间移动 4 次的中位数从 737.39 降至 5.83 毫秒。确认点击至首轮重绘从 470.87 降至 8.06 毫秒。[原版](../../build_qa/align-speed-1221/before-23.log)与[新版](../../build_qa/align-speed-1221/after-23.log)各一次从确认到提交结束分别为 1,467 和 1,032 毫秒。后台移动完成时间与交互响应时间分开记录。
- 额外用最大场景连续切换 60 次。[普通缩放](../../build_qa/align-speed-1221/long-23.csv)中位数 6.18，P95 6.46，最大 6.95。[两倍缩放](../../build_qa/align-speed-1221/scaled-23.csv)中位数 5.53，P95 5.77，最大 6.04。对应逻辑视口分别为 658 × 372 和 181 × 164，不能据此比较缩放性能。两次四视图完整细节分别在 [2,270](../../build_qa/align-speed-1221/long-23.log)、[2,239](../../build_qa/align-speed-1221/scaled-23.log) 毫秒后显示。
- [模拟停留与换点](../../build_qa/align-speed-1221/verify-23.csv)在 10 和 105 毫秒间隔交替触发鼠标动作，12 次响应中位数 7.09，P95 9.20。检查旧图失效，换回同一顶点后顶视图图像逐像素一致。测试在后台刷新时换点、Esc 取消和重新进入，检查悬停与取消不改草稿。确认后版本只增一次，逐个比较全部固体的上下界，移动量为 (1024, 1024, 128)，目标固定，按一次 Ctrl+Z 后原始字节相同。
- [普通缩放](../../build_qa/align-speed-1221/functional-1.log)和[两倍缩放](../../build_qa/align-speed-1221/functional-2.log)各 6 项通过。含隐藏组、透明固体、远裁剪、间隙、蓝绿标记、跨视图、误点、岩壁和独立练习图。[Vulkan 专项](../../build_qa/align-speed-1221/vulkan.log)通过，旧 OpenGL 设置下 MAP 3D、F5、切图后 3D 都使用 NVIDIA GeForce RTX 5070 上的 Vulkan。[目录检查](../../build_qa/align-speed-1221/modules.log)未见文件名含 OpenGL 的模块。[启动检查](../../build_qa/align-speed-1221/smoke.log)退出码 0。[测试版哈希](../../build_qa/align-speed-1221/files.txt)。

## 瓶颈和改动

原 `MapViewport::hoverPointLink` 请求重建场景，`drawPointLink` 每次重新遍历候选、投影并绘制选区每个面。现在共享按地图顺序划分的候选集，保留实际顶点距离、可见组和深度判定。鼠标变化复用底图，移动层达到 128 块时先按各块范围合成预览。正交视图用投影包围框，透视视图按中心深度估算，斜面或近处轮廓可能有偏差。密集标记先显示部分真实顶点。图层按视角、尺寸、可见性、选区和位移更新，旧任务取消，原始坐标用于确认。

[首版优化](../../build_qa/align-speed-1221/trial-23.csv)切换目标仍需约 19 毫秒。[逐视图日志](../../build_qa/align-speed-1221/trace-23.log)显示某个正交视图约占 11.5 毫秒，启动工具时视口还会从 372 缩到 361。调整提示显隐顺序并改用矩形四角计数后，重叠区只需合成一次。[第二轮](../../build_qa/align-speed-1221/detail-23.log)测得停稳后完整轮廓约 2,367 毫秒，之后在后台仅对已完全被同色不透明预览覆盖的面跳过重复绘制。

两倍缩放[首次压力测试](../../build_qa/align-speed-1221/dpi-23.log)未框选到预期数量。[复现日志](../../build_qa/align-speed-1221/layout-23.log)确认实际顶视图只有 181 × 164。测试把最小比例固定为 0.01，实际为 0.005575。修正合成测试的投影和空白点坐标后通过，未调整编辑器的拾取容差。

## 条件与复现

[基线](../../build_qa/align-speed-1221/baseline.txt)为 56a1d5b 加 83 项未暂存、61 项未跟踪，无暂存。保留已有工作区。[配置](../../build_qa/align-speed-1221/config.log)及构建日志 [1](../../build_qa/align-speed-1221/build.log)、[2](../../build_qa/align-speed-1221/before-build.log)、[3](../../build_qa/align-speed-1221/trial-build.log)、[4](../../build_qa/align-speed-1221/detail-build.log)、[5](../../build_qa/align-speed-1221/verify-build.log)、[6](../../build_qa/align-speed-1221/dpi-build.log)。使用同一 Windows x64、MSVC 2022、Qt 6、Ninja Release、GoogleTest。用 [PointLinkTerrainPreview](../../tests/integration/terrain_motion.cpp) 生成山体、岩石、桥及定位方块。场景按全图取景，窗口请求 1916 × 1040，顶视图框选后在四个目标角间循环。CSV 的 input_us 量到事件返回，total_us 量到 Qt 本轮 UpdateRequest 处理完毕，两列单位均为微秒。记录顶视图和相机实际绘制次数。两版初始视图和操作一致，原版进入工具后视口短暂变矮，新版保持原尺寸。未测物理鼠标到显示器的端到端延迟。

以下在项目根目录新建测试工作区，复现新版。原版数据是在同一工作区加入测量用例、改动预览代码之前记录的。

```powershell
$b='build_qa/align-speed-repeat'
New-Item -ItemType Directory "$b/tmp" | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'; $env:UseSharedCompilation='false'; $env:QT_SCALE_FACTOR='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON *> "$b/config.log"
if ($LASTEXITCODE) {Get-Content "$b/config.log" -Tail 12; exit 1}
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_ALIGN_SAMPLES='12'
foreach ($c in 4,12,23) {
    $env:GAMS_ALIGN_COLUMNS="$c"
    $env:GAMS_ALIGN_PERF="$pwd/$b/after-$c"
    & "$b/gams_ui_tests.exe" --gtest_filter=ViewPerformance.PointLinkTerrainPreview
}
$env:GAMS_VIEW_TRACE='1'
$env:GAMS_ALIGN_DETAIL='1'
$env:GAMS_ALIGN_COLUMNS='23'
$env:GAMS_ALIGN_SAMPLES='60'
foreach ($factor in 1,2) {
    $env:QT_SCALE_FACTOR="$factor"
    $env:GAMS_ALIGN_PERF="$pwd/$b/extended-$factor"
    & "$b/gams_ui_tests.exe" --gtest_filter=ViewPerformance.PointLinkTerrainPreview
    & "$b/gams_ui_tests.exe" '--gtest_filter=MapEditor.PointLink*:BeginnerGuide.PointLink*:ViewPerformance.PointLinkMask*'
}
$env:QT_SCALE_FACTOR='1'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
```

## 未验证与清理

只测合成数据、内置练习和固定样例。未修改真实地图，未启动游戏或 HLDS，未测其他显卡、超大点实体混合选区或长时间内存变化。未执行全量回归、打包或发布。性能数据为本机实测，未估算其他硬件帧率。

保留本报告、测试版和所需依赖、日志、截图、CSV 与测试源码。按[本轮清单](../../build_qa/align-speed-1221/rebuildable.csv)逐文件复核实际位置、大小、时间戳、链接属性和占用。

[实测清理](../../build_qa/align-speed-1221/cleanup.log)移除 448 个本轮可重建文件，包括编译中间文件、测试工具和缓存。按文件长度合计 590,553,719 字节（563.20 MiB），清单剩余 0 项。[清理后启动](../../build_qa/align-speed-1221/after-clean.log)退出码 0，测试版哈希不变。[工作区状态](../../build_qa/align-speed-1221/final-status.txt)已核对，无新增暂存，git diff --check 通过。
