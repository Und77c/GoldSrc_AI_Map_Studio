# 第 26 轮 Vulkan 优化 · F5 首次转头

2026-12-18。在合成大场景 Abyss_mdl，首次转头同步重绘的中位数从 36.66 降到 31.73 毫秒，缩短约 13%。按下 F5 到处理完首轮窗口更新的中位数也从 144.57 降到 117.98 毫秒。首次转头仍有停顿，四次均超过 60 Hz 对应的 16.67 毫秒。

## 首次转头实测

同机交替运行第 25 轮和第 26 轮，每图每版 4 个独立进程。每次进 F5 后立即设置第一个视角并同步重绘。下表为大场景各次耗时，单位为毫秒。每版只有四次首次转头样本。

| 版本 | 第 1 次 | 第 2 次 | 第 3 次 | 第 4 次 | 中位数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 第 25 轮 | 35.78 | 37.14 | 36.18 | 39.14 | 36.66 |
| 第 26 轮 | 31.02 | 32.44 | 29.93 | 33.72 | 31.73 |

首圈前五次同步重绘合计用时的中位数从 117.65 降到 111.11 毫秒。第 1 步单独看，22.49 → 22.71 毫秒。第二圈第 0 步重复首转视角时为 13.34 → 13.33 毫秒。[进入、前五步和第二圈第 0 步](../../benchmarks/round26/turns.csv)。

小场景 Reef 的首次转头由 12.64 降到 9.84 毫秒，缩短约 22%。进入 F5 由 38.38 降到 30.54 毫秒。前五次重绘合计的中位数由 38.38 降到 32.62 毫秒。

## 固定路线和点选

每圈 128 个视点，合并 4 次为每版每圈 512 步。第 0 步包含在整圈中。P95 取排序后第 ⌈0.95n⌉ 项。下表是旧版 → 新版的同步重绘耗时，单位为毫秒，慢帧指超过 1000/60 毫秒。

| 场景 | 中位数 | P95 | 最慢 | 慢帧数 |
| --- | ---: | ---: | ---: | ---: |
| Abyss_mdl 首圈 | 8.25 → 8.04 | 18.45 → 17.79 | 39.14 → 33.72 | 58 → 44 |
| Abyss_mdl 第二圈 | 6.37 → 6.48 | 13.75 → 13.93 | 17.38 → 16.73 | 3 → 1 |
| Reef 首圈 | 3.10 → 2.83 | 6.48 → 5.96 | 12.82 → 10.02 | 0 → 0 |
| Reef 第二圈 | 2.60 → 2.64 | 5.54 → 5.69 | 7.18 → 6.70 | 0 → 0 |

两图第二圈的中位数及 P95 均略有增加。另测线框定时转向时相邻绘制开始之间的间隔，以及鼠标点击从 Qt 派发到返回的用时。表中为中位数 / P95，每图每版点击 192 次。小图点选 P95 多了约 0.11 毫秒，未确认原因。

| 场景 | 线框帧间隔 | 每版间隔数 | 点选 |
| --- | ---: | ---: | ---: |
| Abyss_mdl | 8.00 / 8.91 → 8.00 / 8.78 | 1,988 | 1.73 / 2.14 → 1.64 / 2.02 |
| Reef | 8.00 / 8.71 → 8.00 / 8.85 | 1,990 | 0.53 / 0.74 → 0.56 / 0.85 |

详见[各进程记录](../../benchmarks/round26/runs.csv)和[合并样本](../../benchmarks/round26/summary.csv)。

## 优化方法

- F5 用 Vulkan 绘图，CPU 计算表面阴影。首次转头时，`WalkLighting::sampleSurfaces` 要为新出现的面计算大量通往同一批光源的射线。现在每次调用期间，每盏局部灯可共享一个曾遮住整块采样区域的笔刷编号。新表面先按原有几何规则重新检查整块遮挡，不能证明完全遮住就逐点检测。逐点时先试前一个点和同列之前命中的笔刷，没命中仍查完整遮挡树。太阳光仍查最近的面和天空。
- 对有静态场景及遮挡树、光源数在 1 至 128 之间的漫游，优先让一个任务算完整的小面。大面可按光源拆分，最后按原顺序累加。任务达到 32 个时最多 12 路动态领取，减少工作量不均造成的等待。64 位构建扩大了小面的批次，拆分任务仍按 8,192 个采样点的阈值分批。峰值内存未实测。
- 试验中首次转头记录到 172 张纹理，贴图入队约 0.26 毫秒。试改的合并上传路径没有触发，已撤回该改动。这项计时不含创建纹理、绘制命令和设备执行。没有改分辨率、采样间距、光源数量或测试路线。

## 追踪与画面

每图每版单独追踪一次。Abyss_mdl 首次转头的光照采样耗时从 19.00 降到 12.93 毫秒，笔刷准备总计从 31.53 降到 24.63 毫秒。光照采样包含在笔刷准备时间中。两版该步均提交 5,048 个面，创建 172 张纹理并上传 213,696 字节纹理数据。Reef 同一步光照采样为 5.35 → 2.49 毫秒。两图第二圈都没有新增纹理上传。详见[逐步耗时](../../benchmarks/round26/brushes.csv)及[上传记录](../../benchmarks/round26/diagnostic.csv)。

按[掉帧视点检查方法](../qa/hint-vis.md)核对大图首转位置 (808, −2082, 1482)，偏航 45°，俯仰 0°。这里直接绘制 MAP，没有编译后 BSP 的叶区或 PVS，未改图。16 次正式运行和 4 次追踪，每次 16 张线框和 32 张 F5 图像，共 960 张按场景和视点匹配。[各视点摘要](../../benchmarks/round26/images.csv)与第 25 轮相同。没有逐帧检查。

未验证真实地图、其他设备、直出、32 位构建或动画开启后的同一路线。当前主程序没有 OpenGL 后端，未验证 OpenGL 或后端切换。同步重绘耗时不包括显示器呈现延迟。

## 复测条件

基线为 `550f813` 加第 25 轮结束时的工作区，保留其他未提交改动。沿用 [第 24 轮的合成输入](../../benchmarks/round24/README.md)和 [MapMotion](../../tests/integration/terrain_motion.cpp) 固定路线。Windows、MSVC 2022 x64、Qt 6.8.1、Release。线框和 F5 均核对 Vulkan、RTX 5070、1004×647。使用窗口合成，关闭限帧与动画。每图按旧、新、新、旧、新、旧、旧、新运行，另各跑一轮追踪。正式结果关闭追踪。

沿用本机 `build_qa/round25/bin` 的 Ninja 构建目录。第 25 轮的测试程序已另存为 `round25base.exe`。测试程序 SHA-256 如下。

- 第 25 轮 `B64F0D10C538FB70CF11F4BC759670F7ED0DF7FB62FC3A817FBE3396E3C0FCF5`
- 第 26 轮 `47769AE1AEBB0CCD27B3C96E6A597CB34BC2F70A89828C2F4721036D47348170`

在 MSVC 2022 开发环境设置第 24 轮的 Qt 环境变量。以下以大场景单次测量为例，每次使用新的 CSV 名称。小场景改用同目录的 Reef.map。追踪另设 `GAMS_PRESENT_TRACE=1`。本机记录保存在 `build_qa/round26/final`。

```powershell
cmake --build build_qa/round25/bin -j 8 --target gams_ui_tests gams
$env:GAMS_BENCH_DIRECT = '0'
$env:GAMS_MOTION_FIXED = '1'
$env:GAMS_MOTION_MAP = "$PWD/build_qa/round12/turbine/Abyss_mdl.map"
$env:GAMS_MOTION_CSV = "$PWD/build_qa/round26/replay.csv"
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter=ViewPerformance.MapMotion
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter="VulkanToolTransparency.*:SoftwareOverlay.*:PointPicking.*:WalkEntities.*:TextureLights.*:Hardware/BrushRendererTest.*:VulkanLifetime.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.VulkanNativePresentationAndFallback:BrushReshape.ViewBadgeEdgeHandleAndClipTwoBrushesFromTop"
```

9 个套件共 [134 项回归](../../build_qa/round26/regression.xml)全部通过。新增 `WalkEntities.FirstTurnShadowBatchesMatchIndividualFacesAcrossOpenings` 用 96 块地面比较批量和逐面计算，覆盖穿过窄缝的光线、完全遮挡、反向提交和切灯。另用 `--gtest_repeat=50` 单独复测，50 次全部通过。构建提示缺少 `.deps/translations/catalogs.json`，未部署 Qt 自带翻译。仅构建 QA 测试版，未打包。
