# 第 24 轮 Vulkan 复测

[结论与限制](../../docs/performance/VULKAN_ROUND24.md)对应本机 `build_qa/round24/verified`。同目录的 `final` 是第一次交替测试，发生在增加露出格快速检查之前，仅用于诊断。两批数据分别汇总。正式结果不混用两批样本。

## 运行环境

从仓库根目录在 MSVC 2022 x64 Developer PowerShell 中执行。使用 Qt 6.8.1、Ninja、C++20、Release 和 Python 3。沿用[第 20 轮](../round20/README.md)的 CMake 配置，把构建目录改为 `build_qa/round24/bin`，无需桌面采样工具。中文 MSVC 的 Ninja 依赖前缀见本机 `build_qa/round24/fix.py`。只构建测试目标和测试版主程序。

```powershell
$q = "$PWD/build_qa/round24"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = "1"
cmake --build "$q/bin" -j 8 --target gams_ui_tests gams gams_tests gams_update_tests gams_mcp_tests
python -B benchmarks/round24/measure.py "$q/verified" "$q/check"
python -B benchmarks/round24/measure.py "$q/final" "$q/initial-check" --initial
pwsh -NoProfile -File benchmarks/round24/replay.ps1 -Name rerun01
```

最后一条命令重跑实窗对照，需保留旧程序并使用新的目录名。测试用临时用户配置，保持测试窗口可见。第 23 轮基线包含此前未提交的修改，不能用 Git 提交直接替代。诊断版旧程序增加了分段计时，正式旧版使用第 23 轮原程序。两图均来自 `build_qa/round12/turbine`，相机、纹理和模型设置见 [MapMotion](../../tests/integration/terrain_motion.cpp)。

| 输入 | SHA-256 |
| --- | --- |
| 第 22 轮 round22.exe | `CAC54F53BEEE360495D85BD2E1DF9992D11C684069B96F39F46D654177E253BE` |
| 第 23 轮 baseline.exe | `34631E3F05C42B0A92F38C5C8C39A0982C9E0990C5CD23C71B2176EBC357AE11` |
| 第 23 轮诊断 tracebase.exe | `F48FD8879452368F49563D8C6678D1B1653AA2F72CB69B3AEF32845F1C09AFA5` |
| 第 24 轮初版 round24.exe | `E13E1F7E4A6C824C293EC2C5AD7A0F7B37DDD118D6CD9B3D3632D634051FA71C` |
| 第 24 轮最终版 gams_ui_tests.exe | `1EAC301C218EE5C4CB8E2974B0585FEED2D565CAA3BA5C5E6B45345C993D78E7` |
| Abyss_mdl.map | `65F2DAA74FDEBCA7BCDD7999BA8E9DD90A8F93E6AD85765D9AAB032CE72C75FF` |
| Reef.map | `C3F681701CC5B69721DEC0117D4A0EED496F38EE889F9402BD067EB9F8196F29` |

## 如何读数据

两图固定路线按旧、新、新、旧、新、旧、旧、新运行。大场景在这八次前后各插入一次第 22 轮作参照。每次都是独立进程。Reef 实时移动另按旧、新、新、旧运行。两图两版各另跑一次分段追踪。

- [summary.csv](summary.csv) 合并同场景同版本的所有计时样本。[runs.csv](runs.csv) 列出各进程的统计。[steps.csv](steps.csv) 列出每个视点的毫秒数。P95 取排序后的第 ⌈0.95n⌉ 项。慢帧指用时超过 1000/60 毫秒。对点选和进入 F5，该列仅表示超过同一时长的操作次数。
- `cold` 和 `warm` 各 128 步，步号从 0 开始。`cold0`、`warm0` 分别为第一、二圈的第 0 步，已包含在对应整圈中。`enter` 计按下 F5 至窗口更新返回。`draw` 是线框同步重绘，`wire` 是定时转向时绘制开始之间的间隔，`click` 是进入 F5 前的点选。实时步行 `moving` 只取发生位移的绘制间隔，`flight` 包括原地转向。
- [images.csv](images.csv) 保存相同视点的共同摘要及正式进程数。每次固定路线有 16 张线框和 32 张 F5 图像。另核对追踪运行的图像、同一进程两圈的 F5 画面、设备、起点、视口、步号、重复样本和测试结果。实时移动不逐帧比较。
- [brushes.csv](brushes.csv) 去除截图额外绘制，时间为微秒。以 `brushes_us` 衡量笔刷准备实际耗时。`other_us` 仅扣除光照采样和面提交。四个 `*_sum_us` 字段为各组笔刷检查、顶点变换、面遮挡、入队的耗时之和。并行时会重叠，不能相加当作帧时间。`traversal_us` 和 `merge_us` 只在并行执行时填写。`compact_us` 计最后的遮挡复查和队列整理。`ahead_us` 计预取入口。
- [diagnostic.csv](diagnostic.csv) 统计 GPU 上传和资源创建，包含每圈 16 次计时外的截图绘制。追踪有计时开销，所有正式计时均关闭追踪。

## 回归

在新窗口设置上面的 Qt 环境及 `$q`。桌面测试单独直接运行，以保留 XML 并允许长时间压力测试完成。地形输出文件需使用新名称。固定和实时路线由上面的脚本单独执行。

```powershell
ctest --test-dir "$q/bin" -E desktop_workflow --output-on-failure
$env:GAMS_BENCH_DIRECT="0"
$env:GAMS_TERRAIN_CSV="$q/terrain-rerun.csv"
$env:GAMS_BOUNDARY_QA="1"
$env:GAMS_TURBINE="$PWD/build_qa/round12/turbine"
$env:GAMS_SOAK_SECONDS="12"
$env:GAMS_ENDURANCE_ASSETS="$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_SECONDS="8"
$env:GAMS_EDIT_BENCH="$env:GAMS_TURBINE/Reef.map"
$env:GAMS_PERF_BSP="$PWD/tests/fixtures/compiled/room.bsp"
& "$q/bin/gams_ui_tests.exe" "--gtest_output=xml:$q/recheck.xml" *> "$q/recheck.log"
```

本机运行日志为 `currentbuild.log`、`target.log`、`ctest.log`、`full.log` 和 `full.xml`，位于 `build_qa/round24`。核心测试组在 CTest 的 90 秒总时限到达时中止。另开新窗口，设好 Qt 环境，用下面的命令从头执行同一程序，未修改单项断言和时限。

```powershell
Push-Location "$q/bin"
try {
    & ./gams_tests.exe "--gtest_output=xml:$q/core-recheck.xml" *> "$q/core-recheck.log"
} finally { Pop-Location }
```

另见本机 `extra.ps1`。它提取桌面运行失败的用例名，分别用两版程序单独执行。再给需要额外输入的两个视口测试提供合成数据。`LargeMapLifecycle` 硬编码了两个文件名，在独立的 `synthetic-lifecycle` 目录下分别用 Abyss_mdl 和 Reef 的副本填充这两个位置，附上同源 WAD、模型和精灵。没有读取相应名称的真实地图。`FixedCameraViewportBenchmark` 使用 Reef，设置 `GAMS_BENCH_MAP=1`。这两项不纳入正式性能统计。

补跑可选网格测试时，在新窗口设好 Qt 环境，使用空目录保存每版的 `vulkan.json`。比较 `image`、`views` 和各轮 `selected`，同时检查测试日志的断言结果。

```powershell
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK="$q/grid-rerun.map"
python -B tests/fixtures/viewport_grid.py $env:GAMS_SYNTHETIC_VIEW_BENCHMARK
foreach ($exe in "baseline","gams_ui_tests") {
    $env:GAMS_ASSISTANT_QA=(New-Item -ItemType Directory "$q/grid-rerun-$exe").FullName
    & "$q/bin/$exe.exe" --gtest_filter=AssistantAcceptance.VulkanComparison *> "$q/grid-rerun-$exe.log"
}
```
