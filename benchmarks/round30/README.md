# 第 30 轮 Vulkan 线框和 F5 无限视距复测

使用[第 29 轮生成方法](../round29/README.md)和同一组[合成输入](../round29/inputs.csv)。已有文件直接核对 SHA-256。保持 `build_qa/round29/maps` 作为测试输入目录，结果使用新文件名。详见[第 30 轮记录](../../docs/performance/VULKAN_ROUND30.md)。

在项目根目录的 x64 MSVC 2022 环境下使用已配置的 Release QA 工作区。以下示例单独复测最大图的无追踪短路线。

```powershell
cmake --build build_qa/round25/bin -j 8 --target gams_ui_tests gams
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:GAMS_BENCH_DIRECT = '0'
$env:GAMS_STRESS_MAP = 'prisms_65028_8323572.map'
$env:GAMS_STRESS_SHORT = '1'
$env:GAMS_PRESENT_TRACE = $null
$env:GAMS_VIEW_TRACE = $null
$env:GAMS_MOTION_CSV = "$PWD/build_qa/round30-replay.csv"
& build_qa/round25/bin/gams_ui_tests.exe --gtest_filter=ViewPerformance.UnlimitedFaces
```

每个测试单独启动进程。常规组 `_a` 清除 `GAMS_STRESS_SHORT`，覆盖五张图，最大柱体的常规组为本轮新增。短组 `_short` 测最大和最小柱体。追踪组 `_trace` 在短组基础上将两个 TRACE 环境变量设为 1，覆盖全部五张图。每步只取日志中相应标记后的第一帧，排除额外的截图绘制。

- [timings.csv](timings.csv) 包含单步同步重绘、点选、打开、进入 F5 和两遍首视点的画面哈希。只对照相同路线及选中状态。
- [summary.csv](summary.csv) 中 `turn` 是 `cold` 第 0 步。P95 取升序第 ⌈0.95 × n⌉ 项。`over_60hz` 统计超过 16.67 毫秒的次数。
- [wire.csv](wire.csv) 记录缓存建立之后的三步线框重绘。[wire_first.csv](wire_first.csv) 另列首次完整线框帧，取每次追踪的第一条 `stress wire=` 之前最后一条 `r12frame`。
- [trace.csv](trace.csv) 的 `lanes` 表示并行队列数，`passes` 为本帧处理的批数，0 表示使用串行路径。`queued` 包含后续可能重新遍历的预处理面，`submitted` 计实际提交面。各线程累计耗时不能直接相加当作帧耗时。
- [resources.csv](resources.csv) 记录约每 0.67 秒采样的 Windows 进程工作集峰值、私有内存和整卡显存，单位 MiB。整卡读数来自 `nvidia-smi`，包括其他进程，可能漏掉瞬时峰值。

运行 `python -B benchmarks/round30/check.py` 可复核本机记录的帧数、截图、缓存和队列。该检查按本次 6 组并行的设备验证，其他 CPU 的队列数可不同。
