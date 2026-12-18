# 第 29 轮 · Vulkan 无限视距面数压力测试

使用 [generate.py](generate.py) 在项目的 `build_qa/round29/maps` 下创建合成 MAP，已有同名文件时停止。无需游戏、地图编译器或真实地图。地图用于源 MAP 视口压测，坐标和规模不适用于实际游戏。结果见[实测记录](../../docs/performance/VULKAN_ROUND29.md)。

## 场景

两类图都有一个出生平台、一个远处的独立标记物、前方的多层固体阵列、一个出生点和一盏灯。地面高度为 0，出生点为 (0, 0, 37)，灯位于 (0, 256, 256)。地图只使用一种材质 SLATE。测试时在同一目录放入第 24 轮的合成 lagoon.wad，SHA-256 为 `6E401448179A95E9BB821142089147FC5AD432336ACC2BF9B07B9C6A7800EB9A`。

源 MAP 解析器允许的实体、字段、固体和面合计最多 8,388,608 项。单个固体最多 128 个面可进入当前 3D 场景。这里的极限指给定场景达到上述预算。面数和固体数不等同于单帧可见面数。

| 类型 | 固体数 | 源面数 | 其他节点（不含固体） |
| --- | ---: | ---: | ---: |
| 多面柱体 | 512 | 65,536 | 8 |
| 六面体 | 65,536 | 393,216 | 11 |
| 多面柱体 | 8,192 | 1,048,576 | 8 |
| 六面体 | 1,198,371 | 7,190,226 | 11 |
| 多面柱体 | 65,028 | 8,323,572 | 8 |

最大多面柱体图的前 65,027 个固体各 128 面，最后一个 116 面。每个侧面的三个点都来自整数坐标。生成器先按角度排列互素方向的边，再闭合成凸多边形，避免使用重复平面凑数。两张最大图的面数、固体数与其他节点数相加正好等于上限。

## 复测

沿用本机 MSVC 2022 x64 Release 测试工作区，使用 Qt 6.8.1 的 Windows 平台插件。以下生成命令适用于空目录。数量参数为固体数，0 表示按当前预算生成最大图。

```powershell
python -B benchmarks/round29/generate.py prisms 512 8192 0
python -B benchmarks/round29/generate.py boxes 65536 0
Copy-Item build_qa/round12/turbine/lagoon.wad build_qa/round29/maps
cmake --build build_qa/round25/bin -j 8 --target gams_ui_tests
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:GAMS_BENCH_DIRECT = '0'
$env:GAMS_STRESS_MAP = 'prisms_65028_8323572.map'
$env:GAMS_MOTION_CSV = "$PWD/build_qa/round29/replay.csv"
$env:GAMS_STRESS_SHORT = '1'
$env:GAMS_PRESENT_TRACE = '1'
$env:GAMS_VIEW_TRACE = '1'
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter=ViewPerformance.UnlimitedFaces
```

每次使用新的 CSV 路径。常规组清除 `GAMS_PRESENT_TRACE`、`GAMS_VIEW_TRACE` 和 `GAMS_STRESS_SHORT`。短组打开追踪，在两次 `stress lap` 标记之间读取第一条 `r22lit`、`r12cpu`、`r12frame`，排除额外的截图重绘。这里只统计一次完整重绘的耗时。计时包含同步回读，不代表直接呈现时的显示器帧间隔。

窗口运行时使用 GoogleTest 的临时用户配置。视距与模型视距均设为 0。测试会暂时切至 32,768，再恢复到 0，用同一视点中央 64×64 像素验证 56,000 单位外的标记物确实消失并重新出现。没有在用户的日常配置中修改视距。

两张最大图都生成后，可单独运行解析边界测试。测试对每张图先完整解析，再在内存副本最后一个固体内插入一行面定义，检查是否返回 `map.budget`。原文件保持不变。

```powershell
$env:GAMS_STRESS_BUDGET = '1'
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter=ViewPerformance.StressMapRejectsOneExtraFace
```
