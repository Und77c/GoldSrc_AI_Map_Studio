# 第 27 轮 Vulkan 优化 · F5 转头前的遮挡预查

2026-12-18。合成大场景 Abyss_mdl 首次转头的同步重绘中位数从 31.85 降至 28.85 毫秒，缩短约 9%。转头后前五次重绘合计的中位数从 110.79 降至 93.80 毫秒。首圈 512 帧里超过 60 Hz 单帧预算的从 51 帧降至 13 帧。

## 转头实测

第 26 轮和第 27 轮在同一台机器上交替测试。每版 4 个独立进程，各有 1 次进入 F5 和首次转头。表中列出中位数，单位为毫秒。前五步合计先对每个进程求和，再取中位数。

| Abyss_mdl | 第 26 轮 | 第 27 轮 |
| --- | ---: | ---: |
| 进入 F5 | 121.49 | 116.94 |
| 第 0 步，首次转头 | 31.85 | 28.85 |
| 第 1 步 | 22.92 | 19.61 |
| 第 2 步 | 20.48 | 17.41 |
| 第 3 步 | 17.63 | 14.24 |
| 第 4 步 | 17.94 | 14.46 |
| 第二圈第 0 步 | 13.90 | 10.88 |

四次首转分别为 34.13、31.70、32.00、29.87 → 28.80、27.95、28.90、30.18 毫秒。第 4 次略慢，四次前五步合计都缩短了。进入 F5 时还没有本次漫游的上一帧记录，不能把进入时间的差异归因于预查。详见[逐次数据](../../benchmarks/round27/turns.csv)。

四次首圈慢帧数分别为 13、13、13、12 → 3、3、4、3。新版每次第 0、1、2 步都超过 1000/60 毫秒，另有一次在第 105 步。按[掉帧视点排查方法](../qa/hint-vis.md)核对起始眼位 (808, −2082, 1482)，偏航 45°。第 105 步按测试路线为 (1018, −1872, 1482)，偏航 −250.3125°。两处俯仰均为 0°。直接绘制源 MAP，没有编译后 BSP 的叶区或 PVS，未改图。

## 固定路线与点选

F5 每图每版每圈 4 × 128 次。计时从设定视点到同步重绘结束，截图单独执行。表中为毫秒，P95 取从小到大第 ⌈0.95 × 样本数⌉ 项，慢帧指耗时超过 1000/60 毫秒。这里没有测显示器实际出帧间隔。

| 场景和路线 | 中位数，旧 → 新 | P95，旧 → 新 | 最大值，旧 → 新 | 慢帧数，旧 → 新 |
| --- | ---: | ---: | ---: | ---: |
| Abyss_mdl 首圈 | 7.81 → 7.47 | 17.87 → 15.31 | 34.13 → 30.18 | 51 → 13 |
| Abyss_mdl 第二圈 | 6.16 → 6.14 | 13.87 → 10.54 | 15.91 → 12.42 | 0 → 0 |
| Reef 首圈 | 3.04 → 2.86 | 6.64 → 5.97 | 10.59 → 10.31 | 0 → 0 |
| Reef 第二圈 | 2.57 → 2.55 | 5.64 → 5.61 | 6.77 → 6.49 | 0 → 0 |

| 主视口项目 | 样本数，旧 → 新 | 中位数，旧 → 新（毫秒） | P95，旧 → 新（毫秒） |
| --- | ---: | ---: | ---: |
| Abyss_mdl 线框帧间隔 | 1988 → 1988 | 8.001 → 7.999 | 8.664 → 8.718 |
| Abyss_mdl 点选 | 192 → 192 | 1.713 → 1.742 | 2.136 → 2.083 |
| Reef 线框帧间隔 | 1990 → 1991 | 8.001 → 8.002 | 8.720 → 8.694 |
| Reef 点选 | 192 → 192 | 0.536 → 0.536 | 0.729 → 0.690 |

大图线框 P95 增加约 0.05 毫秒，点选中位数增加约 0.03 毫秒。小图新版线框有一次 17.02 毫秒。Reef 只有 6,234 个笔刷，未达到 12,000 个笔刷的并行门槛，首次转头 9.85 → 9.66 毫秒。线框、点选及小图的波动均不能归因于本次预查。详见[汇总](../../benchmarks/round27/summary.csv)和[各次运行](../../benchmarks/round27/runs.csv)。

## 做法和取舍

大场景的不透明笔刷分组计算，各组在合并前看不到其他组的墙。现在 `WalkBatch` 只记住可能有用的笔刷索引。下帧用当前相机、几何、显示组、透明度和贴图重新判断，先将新算的遮挡范围交给各组。预查生成的绘制请求全部丢弃，正常遍历仍按原顺序提交。超出队列限额时清空预查结果，沿用串行回退。

只对满足并行条件的 Vulkan 明暗视图启用。上一帧合并后至少有 1,800 个面时，按投影包围矩形面积从至少 512 格的候选面里取最大的 160 个，再合并重复的笔刷索引。候选数量上限试过 24、64、160、320、512。单次诊断中，大场景首圈的笔刷准备累计分别约 894、863、778、847、812 毫秒。这是选择阈值的依据，未证明它在其他场景最优。该轮试验用临时排序，最终实现用固定容量的堆，另行测速。

## 画面和工作量核对

单独开启追踪，每图每版各跑一次。[逐步记录](../../benchmarks/round27/brushes.csv)中每图 257 个视点逐一对齐，两版最终提交的面数全部相同。大图第一次转头，合并前入队的面从 22,869 降到 9,018，最终仍提交 5,048 个。首圈累计入队从 1,159,294 降到 489,142，最终均提交 286,685 个。剔除截图引发的额外重绘后，首圈笔刷准备累计 957.51 → 823.45 毫秒。

首次转头仍有额外工作。该次追踪中，首次转头的笔刷准备为 25.22 → 25.51 毫秒，其中光照采样 13.02 → 14.75 毫秒。两版均创建 172 张纹理，上传 213,696 字节。第二圈同一视点新版采样 1.09 毫秒，未创建纹理。单次追踪只能定位剩余开销，不能据此断定首帧的提速来源。[绘制追踪](../../benchmarks/round27/diagnostic.csv)的整圈统计含截图引发的额外 16 次重绘。

16 次正式运行与 4 次追踪每次各取线框 16 张、F5 32 张，共 960 张。同一场景同一抽样位置的画面哈希都一致，[96 个抽样位置的哈希表](../../benchmarks/round27/images.csv)与第 26 轮相同。未覆盖每一帧、真实地图、其他显卡或直接呈现模式的帧间隔。当前主程序没有 OpenGL 后端，未测 OpenGL 及其与 Vulkan 的切换。

## 复测条件

基线为 `550f813` 加第 26 轮结束时的未提交工作区。Windows、MSVC 2022 x64、Qt 6.8.1、Release。实窗日志核对线框和 F5 均为 Vulkan、RTX 5070、1004×647。使用[第 24 轮的两张合成图](../../benchmarks/round24/README.md)，输入哈希相同。固定路线沿用 [MapMotion](../../tests/integration/terrain_motion.cpp)，关闭直出、限帧和动画。每图按旧、新、新、旧、新、旧、旧、新运行，每版另开一次追踪。

沿用本机 `build_qa/round25/bin`，原始日志在 `build_qa/round27/final`。测试程序 SHA-256 如下。

- 第 26 轮 `round26base.exe` 为 `47769AE1AEBB0CCD27B3C96E6A597CB34BC2F70A89828C2F4721036D47348170`
- 第 27 轮 `gams_ui_tests.exe` 为 `6838496BE96F5464770D8F91D7D330427A5D6DFAA7B7C053085ACA3283EA46EB`

在 MSVC 2022 开发环境中设置第 24 轮的 Qt 环境变量。以下为单次大图命令。每次使用新的 CSV 文件名，小图改用同目录的 Reef.map。正式计时关闭追踪，诊断另设 `GAMS_PRESENT_TRACE=1`。

```powershell
cmake --build build_qa/round25/bin -j 8 --target gams_ui_tests gams
$env:GAMS_BENCH_DIRECT = '0'
$env:GAMS_MOTION_FIXED = '1'
$env:GAMS_MOTION_MAP = "$PWD/build_qa/round12/turbine/Abyss_mdl.map"
$env:GAMS_MOTION_CSV = "$PWD/build_qa/round27/replay.csv"
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter=ViewPerformance.MapMotion
$filter = 'VulkanToolTransparency.*:SoftwareOverlay.*:PointPicking.*:WalkEntities.*:TextureLights.*:Hardware/BrushRendererTest.*:VulkanLifetime.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.VulkanNativePresentationAndFallback:BrushReshape.ViewBadgeEdgeHandleAndClipTwoBrushesFromTop'
& build_qa/round25/bin/gams_ui_tests.exe "--gtest_filter=$filter"
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter=WalkEntities.VulkanWalkRechecksPreviousOccludersAfterMotionAndSceneChanges --gtest_repeat=5
```

9 个测试套件的 135 项回归全部通过。新增的前墙移动、开孔、透明、删除及视口缩放对照另跑 5 次均通过，逐像素匹配关闭遮挡剔除的结果。仅构建 QA 测试版，未打包。Qt 部署时提示缺少 `.deps/translations/catalogs.json`，未部署 Qt 自带翻译。
