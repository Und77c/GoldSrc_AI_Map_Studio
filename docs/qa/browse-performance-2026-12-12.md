# GAMS 浏览与加载性能对照 · 2026-12-12

## 范围与方法

基线为 `8791463` 加上工作区已有的[批量纹理优化](wad-performance-2026-12-12.md)。在同一台机器上使用 MSVC 2022、Qt 6.8.1、Release、Vulkan、NVIDIA GeForce RTX 5070，关闭独立视口对照构建。主视口、F5 和硬件光追模式均核对过设备输出。使用合成 MAP 和模型。唯一的实际资源为用户指定目录下的 WAD，只读访问，未启动游戏或 HLDS。

以下实测单位为毫秒，每格是中位数 / P95。除表内注明外各测 3 轮，3 个样本的 P95 就是最大值，不能用来预测极端耗时。没有清空 Windows 文件缓存。控件测试计入处理事件和抓图的开销，不能换算成显示器呈现延迟。

## 大场景与模型实测

合成 grid-rich-lit 场景有 6400 个世界笔刷，出生点为 (-512, -512, 280)。F5 在纹理模式下重新建立漫游场景，分别取启动调用之后的第一次和第二次抓图，视口为 583 × 302。灯数对照只更改点光源数量。

| 操作 | 优化前 | 优化后 |
| --- | ---: | ---: |
| 无灯 F5 首帧 | 6.09 / 6.39 | 6.60 / 6.61 |
| 单灯 F5 首帧 | 2369 / 2389 | 123 / 124 |
| 四灯 F5 首帧 | 8117 / 8147 | 185 / 187 |
| 四灯同视点第二帧 | 15.04 / 15.08 | 12.91 / 13.00 |
| 打开 MAP 调用 | 161.51 / 165.73 | 106.18 / 106.70 |
| 随后全图取景及抓图 | 173.51 / 174.92 | 135.36 / 136.47 |
| 首次切硬件光追 | 305.69 / 314.53 | 110.76 / 145.93 |
| 同视点切回硬件光追 | 21.41 / 21.88 | 19.79 / 21.02 |
| 3000 个不同缺失模型路径，6 次 | 2633 / 2768 | 227 / 228 |
| 第六个目录命中 500 个不同模型，首次刷新 | 1331 / 1368 | 920 / 934 |
| 同一批模型再次刷新 | 575 / 583 | 148 / 161 |

模型测试在地图目录外配置 6 个搜索目录，使用同一合成风扇模型的不同文件名。仍需逐一读取首次命中的文件。未验证大型复杂模型。

另用 576 笔刷网格在 483 × 252 的固定视点测 3 轮，每轮重绘 720 次、点选 100 次，取各轮统计量的中位数。重绘耗时从 0.307 / 0.490 变为 0.304 / 0.485，点选从 0.553 / 0.815 变为 0.475 / 0.753。重绘差别很小。这项记录的是同步操作耗时，点选不含下一帧，未测屏幕实际帧间隔。

8 种 3D 模式、3 种灯数下的 F5 首帧、顶视图、正视图和侧视图，共 14 对 PNG 文件前后 SHA-256 全部相同。只验证这些视点。源 MAP 没有编译后的叶区和潜在可见集，本次未进行 BSP 的 HINT 或 VIS 调整。

## 纹理实测

只读扫描指定纹理目录下的 163 个 WAD，161 个来源、19325 个可预览条目、12433 个同名优先级生效的条目。保留原有 7 条警告。另跑 3 轮独立纹理测试，目录加载中位数 332 ms。467 张纹理压力场景开关点选共 6 次画面摘要均为 `e667aba9ebefd022243659ce88a8f15436e90d6e8f7c6939ef92b060c1162224`，与此前记录一致。

| 操作 | 优化前 | 优化后 |
| --- | ---: | ---: |
| 侧栏加载并抓图 | 591.28 / 597.95 | 459.08 / 473.50 |
| 侧栏允许复用后重载 | 410.31 / 420.91 | 326.60 / 335.72 |
| Shift+T 首次打开 | 332.21 / 342.62 | 199.68 / 211.96 |
| Shift+T 再次打开 | 284.70 / 287.91 | 160.33 / 194.13 |
| 清空搜索 | 85.39 / 89.18 | 12.97 / 13.78 |
| 缩放到 50% | 83.11 / 86.17 | 25.85 / 26.38 |
| 单包切回全部 | 96.36 / 98.68 | 28.52 / 29.25 |
| 全部纹理连续翻页，72 次 | 6.82 / 36.94 | 6.83 / 35.08 |
| 单包连续翻页，72 次 | 4.14 / 5.55 | 4.30 / 6.39 |
| 侧栏连续翻页，75 次 | 8.93 / 42.57 | 9.40 / 45.16 |

**快速翻页没有稳定收益**。侧栏连续翻页的 P95 略升。页面所需的大包未缓存时仍会同步校验，单次进程读取计数最多增加约 57 MiB，不能据此推断物理磁盘读取量。

另做一组每页等 120 ms 的侧栏测试，每轮 25 页，3 轮共 75 页。对照版已包含排序、筛选和宽度缓存，尚未加入并行加载与预读。翻页计时不含等待时间。中位数 / P95 由 7.17 / 42.62 降至 3.13 / 12.61，最慢一次仍为 41.60 ms。翻页计时区间内进程读取计数增加的次数由 39 次降到 6 次。预读把部分工作移到间隙，未测总读取量或进程峰值内存。

## 验证与复测

本轮 8 项 WAD 核心、131 项桌面与视口、26 项补充回归全部通过。桌面启动检查通过。另单独启用只读 WAD 测试 3 轮并补测固定视点 2 轮。没有运行项目全套测试。一次增量构建未重新编译所有引用变更头文件的对象，测试发生异常。在 QA 工作区重编相关对象再链接后，以上回归未再出现异常。

在项目根目录使用已配置的 Release QA 构建运行。合成基准使用本地测试副本。真实纹理测试只在明确指定目录后单独运行。

```powershell
$b = ".\build_qa\review1212"
$env:QT_HASH_SEED = "0"
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$PWD\build_qa\browse-opt-1212\grid.map"
$env:GAMS_BENCH_STATIC = "1"
& "$b\gams_tests.exe" "--gtest_filter=Wad.*"
& "$b\gams_ui_tests.exe" "--gtest_filter=WadBrowser.*:EditorMaterials.*:TextureLights.*:SurfaceProperties.*:VulkanLifetime.*:VulkanReadback.*:Hardware/BrushRendererTest.*:PointPicking.*:WalkEntities.*:InstalledGameModels.*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.ZoomAtExactGrid*:EditorLayoutTest.FixedCameraViewportBenchmark:MapEditor.LargeSceneKeeps*:MapEditor.LargeBrushGeneration*:MapEditor.StrokeExtensionTurnsCamera*:StudioDesktop.TenThousandEntriesSearchLastId"
& "$b\gams_ui_tests.exe" "--gtest_filter=EditorWalkControls.*:SoftwareOverlay.*:AssetBrowser.*:BrushSelection.*:EditorLayers.*:EditorPaths.*"
& "$b\gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark" --gtest_repeat=2
ctest --test-dir $b -R '^desktop_start$' --output-on-failure
$env:GAMS_QA_WAD_DIR = Read-Host "输入只读测试用的 WAD 目录"
& "$b\gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=WadPerformance.*" --gtest_repeat=3
```

上述命令覆盖回归和独立基准。操作分段计时另用本地探针，源码、原始日志和 summary.txt 分别留在 `build_qa/browse-audit-1212` 和 `build_qa/browse-opt-1212`，未纳入版本库。逐页留间隔的记录见后者的 paceBefore.log 与 paceAfter.log。未验证真实地图、其他 GPU、低速磁盘或发布安装包。
