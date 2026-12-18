# 第 25 轮 Vulkan 优化 · F5 斜墙遮挡与深度表合并

2026-12-18。合成大场景 Abyss_mdl 首圈同步重绘耗时中位数降低约 11%，第二圈降低约 8%。首圈 512 帧中超过 16.67 毫秒的从 59 帧降至 50 帧。最慢的仍是首次转头，其中位数增加 1.31 毫秒。

## 实测

每图每版 4 个独立进程。每圈 128 步，每版合计 512 步。下表均为本轮修改前 → 修改后，单位为毫秒。P95 取排序后第 ⌈0.95n⌉ 项，慢帧按超过 1000/60 毫秒统计。

| 场景与操作 | 中位数 | P95 | 最慢 | 慢帧 |
| --- | ---: | ---: | ---: | ---: |
| Abyss_mdl 首圈 | 8.48 → 7.58 | 19.24 → 18.40 | 37.11 → 40.00 | 59 → 50 |
| Abyss_mdl 第二圈 | 6.89 → 6.34 | 14.60 → 14.04 | 16.46 → 16.66 | 0 → 0 |
| Reef 首圈 | 3.16 → 3.02 | 6.53 → 6.18 | 12.38 → 12.80 | 0 → 0 |
| Reef 第二圈 | 2.65 → 2.53 | 5.76 → 5.68 | 6.47 → 6.71 | 0 → 0 |

进入 F5 和第一次转头每图每版各 4 次，表中只列中位数。线框帧间隔和点选列中位数 / P95。线框计相邻绘制开始之间的时间，大图每版 1,988 个样本，小图 1,991 → 1,990 个。点选每版每图 192 次，计 Qt 鼠标事件派发到返回。

| 操作 | Abyss_mdl | Reef |
| --- | ---: | ---: |
| 进入 F5 | 152.67 → 146.43 | 39.26 → 38.42 |
| 首次转头 | 35.14 → 36.45 | 12.14 → 12.32 |
| 线框帧间隔 | 8.00 / 8.84 → 8.00 / 8.68 | 8.00 / 8.75 → 8.00 / 8.66 |
| 点选 | 1.66 / 2.07 → 1.71 / 2.15 | 0.53 / 0.67 → 0.54 / 0.71 |

大图四次首圈中位数都比相同序号的基线低。第二圈有三次较低。点选 P95 上升，本轮未修改点选路径，未确认差异原因。[分次结果](../../benchmarks/round25/runs.csv) · [汇总](../../benchmarks/round25/summary.csv)

## 做了哪些工作

1. `WalkCoverage::project` 原先将一整面斜墙的最远深度写入所有覆盖格，近端后方的物体可能仍进入光照队列。现在按屏幕列求保守的深度上限。新增的 Vulkan 合成用例在旧版提交 6 个三角形，并为遮住的面生成光照贴图。新版只提交 4 个，远端前方的面仍然可见，画面与关闭剔除时逐像素相同。
2. 连续覆盖至少 8 格时，SSE2 用最后 8 格处理不足一组的尾段。重复取最小值不会越过覆盖边界。测试覆盖 7 至 17 格以及两侧相邻像素。
3. `rasterizeMap` 在大型场景并行准备笔刷后，将目标深度表按连续位置分段。每个任务合并所有来源的同一区段，写入互不重叠。等全部结束后才复查跨段的面。小场景仍走单组路径。

每图每版另开一次追踪，计时不混入上表。大图第二圈 128 步，合并深度表累计 66.56 → 33.54 毫秒，笔刷准备累计 848.59 → 791.13 毫秒。每圈实际提交面数大图 289,922 → 286,685，小图 85,641 → 84,545。第二圈两图均未观测到纹理上传。[逐步追踪](../../benchmarks/round25/brushes.csv)不含额外截图重绘，[上传记录](../../benchmarks/round25/diagnostic.csv)包含截图重绘。

大图进入 F5 时创建的纹理减少了 18 张，但首次转头时从 164 张增至 172 张，光照采样从 16.10 增至 18.55 毫秒。部分工作可能推迟到转头时才发生，尚未逐张确认。按[掉帧检查方法](../qa/hint-vis.md)定位，四轮最慢都是第 0 步，眼位 (808, −2082, 1482)，偏航 45°，俯仰 0°。直接绘制合成 MAP，没有编译后 BSP 的叶区或 PVS，未改图。

## 复测条件

基线是 `550f813` 加本轮开始时的工作区改动，保留前几轮未提交的 Vulkan 和光照优化。Windows、MSVC 2022 x64、Qt 6.8.1、Release。主视口和 F5 日志均确认 Vulkan、RTX 5070、1004×647。使用[第 24 轮两张合成图](../../benchmarks/round24/README.md)和 [MapMotion](../../tests/integration/terrain_motion.cpp) 的同一固定路线。线框每 16 步、F5 每 8 步抽样，16 次正式和 4 次追踪共 960 张画面，均匹配各自的[视点摘要](../../benchmarks/round25/images.csv)。未逐帧比较。

本机目录为 `build_qa/round25`，原始日志在 `final`。在 MSVC 2022 开发环境中沿用第 24 轮 Qt 环境，执行以下命令。每次使用新的 CSV 文件名。两图分别按旧、新、新、旧运行，再各跑一次追踪，最后按新、旧、旧、新补测两图。正式运行不设置 `GAMS_PRESENT_TRACE`，追踪才设为 1。

```powershell
cmake --build build_qa/round25/bin -j 8 --target gams_ui_tests gams
$env:GAMS_BENCH_DIRECT = '0'
$env:GAMS_MOTION_FIXED = '1'
$env:GAMS_MOTION_MAP = "$PWD/build_qa/round12/turbine/Abyss_mdl.map"
$env:GAMS_MOTION_CSV = "$PWD/build_qa/round25/replay.csv"
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter=ViewPerformance.MapMotion
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter="VulkanToolTransparency.*:SoftwareOverlay.*:PointPicking.*:WalkEntities.*:TextureLights.*:Hardware/BrushRendererTest.*:VulkanLifetime.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.VulkanNativePresentationAndFallback:BrushReshape.ViewBadgeEdgeHandleAndClipTwoBrushesFromTop"
```

最后一条命令覆盖 9 个套件，133 项全部通过，含 13 项遮挡和 Vulkan 漫游定向测试。[本机回归 XML](../../build_qa/round25/regression.xml) · [优化前新增用例的失败记录](../../build_qa/round25/red.xml)。构建提醒本机缺少 `.deps/translations/catalogs.json`，未部署 Qt 自带翻译。

固定路线计设置视角到同步重绘完成，未测显示器呈现延迟。真实地图、其他设备、直出及开启动画的路线未验证。当前主程序没有 OpenGL 后端，未验证 OpenGL 或后端切换。仅构建 QA 测试版，未打包。
