# F9 固体检查和参数探测

2026-12-19，基于 `8d95164` 和[上一轮编译输入优化](compiler-map-input.md)后的工作区，开始时无暂存差异，36 个已跟踪文件有修改，13 个未跟踪文件。保留现有改动。在 Windows x64 使用 MSVC 2022、C++20、Qt 6.8.1、Ninja 和 Release 配置。只编译本地测试版。

## 实测

| 测量项 | 原中位数 | 新中位数 | 中位耗时减少 | 原 P95 | 新 P95 | 原最大值 | 新最大值 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 长方体检查 | 37.6 | 10.4 | 72.5% | 38.8 | 11.3 | 42.0 | 12.2 |
| 斜面检查 | 57.9 | 55.0 | 5.0% | 60.3 | 56.5 | 61.2 | 56.7 |
| 磁盘 MAP 构建 | 372.0 | 304.8 | 18.1% | 382.1 | 326.2 | 385.0 | 337.2 |
| 草稿构建 | 298.8 | 240.3 | 19.6% | 306.8 | 249.1 | 309.3 | 251.5 |
| 历史重编 | 362.4 | 303.7 | 16.2% | 378.2 | 315.4 | 378.9 | 319.3 |

- 每种输入按旧版、新版、新版、旧版顺序交替测量，每批 10 次，每版各 20 次。中位数为排序后的第 10、11 项均值，P95 取第 19 项。单位为毫秒。不删首轮和慢样本。原始结果见[旧版第一批](../../build_qa/compile-box/old1.xml)、[新版第一批](../../build_qa/compile-box/new1.xml)、[新版第二批](../../build_qa/compile-box/new2.xml)、[旧版第二批](../../build_qa/compile-box/old2.xml)。
- 单独计时 `checkMapInput`。取房间样例的地板，在 120 × 100 个位置各放一个，另将 X 坐标加上 Z 坐标得到斜面组。两组都含一个有效出生点。计时排除 MAP 生成和解析。每次要求所有 12,000 个固体都在，且没有诊断。
- 另计时 `build()` 调用至返回，沿用上轮合成样例。输入为 12,000 个重复的房间地板，WAD 字段放在固体之后。每轮依次运行磁盘、草稿和草稿归档重编三条路径，检查快照和工作副本的实际字节。包括模拟 CSG 的启动、参数探测和构建记录，不含生成测试数据及结果断言。两项测试各自独立，耗时不能相加。

## 确认的重复工作

`checkMapInput` 和 `checkBrushInput` 对常见长方体也要做通用的开放空间判断和多边形裁剪。现在复用站立空间检查中的六面判断，只有三个方向都找到相向的边界、宽度为正、面定义点为范围内整数、贴图轴有效时，才用三个间距相乘。测试覆盖定义面用的单位三角形、面顺序、严格体积阈值、重复面、反向面和无效贴图轴。[原实现的对照断言](../../build_qa/compile-box/controls.xml)和[新版验证](../../build_qa/compile-box/verified/final-quick.xml)。

`CompilerAdapter::detect` 用不存在的输入验证工具是否接受参数。`build` 原先对完全相同的参数再次调用 `verifyInvocation`。[新增用例在修改前失败](../../build_qa/compile-box/baseline-probe.log)，[修改后通过](../../build_qa/compile-box/verified/final-probe.xml)。快速 VIS、指定 RAD 灯光文件且不指定线程数的四阶段测试中，CSG、BSP 的空参数、VIS 的 `-fast`、RAD 的 `-lights input.rad` 各从 2 次降至 1 次，共少启动 4 个进程。线程数为 1 时省 2 次。线程数为 2 时仍会验证具体数值和参数组合。只在本次构建当前阶段使用成功记录，阶段之间不共用。工具文件探测前后及正式执行前核对 SHA-256。

## 分步测量与复核

最初各测 10 次。[旧版形状](../../build_qa/compile-box/before-shapes.xml)、[只改形状](../../build_qa/compile-box/box-shapes.xml)和[新版形状](../../build_qa/compile-box/verified/final-shapes.xml)的长方体中位耗时分别为 37.0、10.2、11.6，斜面为 58.5、55.9、66.9。构建计时见[旧版](../../build_qa/compile-box/before.xml)、[只改形状](../../build_qa/compile-box/box.xml)、[添加模拟工具记录功能](../../build_qa/compile-box/probebase.xml)和[新版](../../build_qa/compile-box/verified/final.xml)。首轮历史重编最大值从 379.6 增至 461.1，故追加上述交替对照，分步数据未混入表格。

为避免 MSVC 本地化包含文件输出导致头文件依赖跟踪不全，新版在独立 verified 目录全新配置和构建。交替测量的旧版用改动探测前的编译库和测试目标文件，单独链接本轮改动前的 `map_diagnostics.cpp`，保留相同的模拟工具记录功能。两版均未开启计时以外的参数记录。[对照构建日志](../../build_qa/compile-box/reference-build.log)、[新版测试构建](../../build_qa/compile-box/verified/final-build.log)、[桌面构建](../../build_qa/compile-box/verified/desktop-build.log)、[测试版](../../build_qa/compile-box/verified/gams.exe)。

[GoogleTest 回归](../../build_qa/compile-box/verified/verified.xml)执行 160 项，155 项通过，0 项失败，5 项因未指定本地 SDHLT、VHLT 或配套压力图跳过。覆盖参数探测、不同线程数、统一命令行、工具选择、续编、取消、超时、输入错误、快照、历史重编、WAD、固体与站立空间检查。单独启用的计时测试和重复核验不另计数。

仅用合成输入、仓库固定样例和模拟阶段工具。没有下载、替换外部编译器，没有改动真实地图、启动游戏或 HLDS。未测真实工具链总耗时、x86、界面交互和全项目回归。未打包或发布。

## 清理复核

先保留报告和证据。按[本轮文件清单](../../build_qa/compile-box/cleanup.csv)核对路径、重解析点、大小和占用，清理中间文件、对照程序和构建缓存 586 项。按删除前长度及删除后路径不存在核算，共 541,977,852 字节（516.87 MiB）。保留测试版、测试程序、依赖和测量数据。`build_qa/compile-box/verified/VBCSCompiler` 下 11 个 DLL 共 2,242,352 字节（2.14 MiB），仍由 .NET 编译服务加载，暂留。

清理后运行 `gams_tests.exe --gtest_filter=MapDiagnostics.BoxPlanes*:CompilerBuild.EachExactProbe*:SnapshotBuild.DiskDraftAndReplay*`，[3 项复测](../../build_qa/compile-box/verified/post.xml)通过，不重复计入回归数。

## 复现步骤

在 MSVC 2022 x64 开发者 PowerShell 中，从工程根目录分别为前后源码配置独立空目录。两边使用本轮相同的计时测试和模拟工具。以下为新版示例。先运行功能回归，然后避开编译负载交替计时。每批使用不同的结果文件名。

```powershell
$qa="$PWD/build_qa/compile-box-rerun"
New-Item -ItemType Directory -Path $qa -ErrorAction Stop
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_tests gams_mock_csg -j 10
cmake --build $qa --target gams -j 9
$name='verified'
& "$qa/gams_tests.exe" "--gtest_filter=Project.*:MapInfo.*:MapDocument.*:MapDraft.*:MapCopy.*:Adapter.*:P15.*:CompilerBuild.*:MapDiagnostics.*:CompilerFixture.*:SnapshotBuild.*:Wad.*:SelectedBrush.*:PlayerClearance.*" "--gtest_output=xml:$qa/$name.xml" *> "$qa/$name.log"
$env:GAMS_SNAPSHOT_BENCH='1'
& "$qa/gams_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=MapDiagnostics.DISABLED_BrushPreflightTiming:SnapshotBuild.DiskDraftAndReplay*" "--gtest_output=xml:$qa/new1.xml"
Remove-Item Env:GAMS_SNAPSHOT_BENCH
```
