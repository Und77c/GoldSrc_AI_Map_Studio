# 编译报告和历史刷新优化前后实测

本轮在同一工作区重新测量了旧版和优化版。从编译完成到看到结果时，2000 条警告造成的窗口停顿从约 1 秒缩短到 34 毫秒，约 1000 条历史造成的停顿从 569 毫秒缩短到 7 毫秒。首次批量读取历史仍需要时间，期间窗口能继续处理事件。

## 比较口径

使用同一 1440 × 900 Qt 窗口、合成房间、模拟 CSG 和相同操作顺序。每个场景每版各 3 轮。在主线程设置 5 ms 定时器，从触发任务前持续到结束后 80 ms。下表取每轮最长回调间隔的中位数，并列出 3 轮中最慢的一次，单位均为毫秒。重新打开报告单独测从激活历史到处理函数返回的时间。回调间隔包含计时周期和系统调度开销，不能当作实际鼠标延迟或 GPU 帧时间。

[优化前原始计时](../../build_qa/compiler-responsive/before.log)和[优化后独立计时](../../build_qa/compiler-responsive/confirm.log)均在没有其他回归任务并行的情况下完成。另保留[与服务回归并行的首次复测](../../build_qa/compiler-responsive/after.log)，该轮未混入表中。

|场景|优化前中位数|优化后中位数|优化前最慢|优化后最慢|
|---|---:|---:|---:|---:|
|完成编译，250 条警告|137.7|25.0|141.6|25.5|
|完成编译，2000 条警告|1058.2|34.2|1084.1|35.0|
|重开 2000 条警告的历史报告|1060.55|39.47|1151.89|39.75|
|一次加入 1000 份历史清单，列表共 1002–1004 条|568.5|7.0|579.6|7.6|
|逐步累积到 1014–1016 条历史|598.0|7.2|601.7|7.5|
|1000 行普通日志|11.5|12.1|11.8|13.1|
|40000 行普通日志|57.1|54.1|60.3|55.5|
|重开 40000 行日志的历史报告|84.5|84.0|86.8|93.5|

### 变化原因和边界

- [桌面窗口](../../apps/desktop/window.cpp)只排版当前 32 条，保留报告统计。页码可直接输入，切换报告回到首页。单独构造 2000 条问题重放时，首条问题进入列表的时间中位数从 996.6 ms 变成 27.3 ms。实际编译报告的总任务时间中位数从 1303.7 ms 降至 266.5 ms。问题列表仍有 2000 条，导出继续使用完整报告。普通日志显示路径没有改动，超长日志仍可能短暂停顿。
- 历史读取转到后台，沿用两组目录和各自的时间顺序，按路径、修改时间和大小复用清单摘要。每次编译仍会核对目录，旧条目可复用。逐步累积实验最后三次，旧版分别插入 1014、1015、1016 项，新版只插入 501、1、1 项。首次插入的 501 项含 500 个新增目录和本次编译。
- 一次性增加 1000 份清单后，第一次任务从触发到完成耗时 795.7 → 787.7 ms，仍包含首次读取。后两次总耗时分别从 774.4、774.6 ms 降至 244.8、235.4 ms。每次都检查清单元数据，外部工具若原地替换文件并保持大小与时间完全相同，列表摘要可能仍沿用旧值，重新打开工程会重读。
- 只验证了合成地图和本机磁盘。未验证大型真实地图、网络磁盘、游戏或 HLDS。没有下载、安装或替换编译器，没有发布或打包。以上为实测，未估算其他机器或场景的表现。

## 功能验证

[原实现的两项新断言失败](../../build_qa/compiler-responsive/red.log)，分别捕获整表显示和列表重建。[修改后专项检查](../../build_qa/compiler-responsive/green.log)验证 65 条问题跨三页、首尾跳转、末条日志行号、JSON 与 HTML 各完整导出 65 条、新报告复位、增删改历史、两组目录顺序、无效清单和快速切换工程。测试源码位于 [desktop.cpp](../../tests/integration/desktop.cpp)。

[服务回归](../../build_qa/compiler-responsive/services.log)通过 123、跳过 5，[桌面回归](../../build_qa/compiler-responsive/desktop.log)通过 89、跳过 9，含四套翻译资源、旧 OpenGL 配置仍使用 Vulkan、历史比较、快照重跑和问题定位。补充本地编译器路径后[服务补测](../../build_qa/compiler-responsive/native-services.log)通过 2，[桌面补测](../../build_qa/compiler-responsive/native-desktop.log)通过 14。[固体预检与可见集计时](../../build_qa/compiler-responsive/extra.log)通过 2。[工作台与 12000 个合成固体](../../build_qa/compiler-responsive/workbench.log)及其余窗口计时合计 6 项通过。统计以优化后同目录所有 XML 的套件名和用例名去重，不计优化前的 red 和 before。合计 **230 个通过，0 个失败，4 个仍跳过**。仍缺少 VHLT，未覆盖的四个用例与[上一轮](compiler-latency.md)相同。

[真实工具复测](../../build_qa/compiler-responsive/native.log)使用本机 Beta 22 x64 中现有 SDHLT 和 HLTools，双线程。各 3 次检测、3 次工作台磁盘编译、3 次 F9，合成房间 12 次编译成功。F9 最长回调间隔分别为 17.0、19.6 ms。该项只复核新版正常编译，未用来计算压力场景的收益。保留同目录 sdhlt0–2 与 hltools0–2 的日志及清单。

## 测试条件与复现

本轮使用 2026-12-19 工作区，main 基线 `8d95164a8c7c8f0520dab058332994400e5768eb` 和[当时的未提交修改](../../build_qa/compiler-responsive/baseline.log)。在同一 build_qa/compiler-responsive 中先构建旧实现，再增量构建新实现。Windows x64、Ryzen 5 5600X、RTX 5070、VS 2022 MSVC 19.44、Qt 6.8.1、GoogleTest 1.15.2，Ninja Release。两个版本均使用同一份[计时代码](../../build_qa/compiler-responsive/latency.cpp)和相同的模拟 CSG 输出。保留[构建注入文件](../../build_qa/compiler-responsive/instrument.cmake)，其中额外声明 window.h 依赖以确保受影响目标重新编译。见[旧版构建日志](../../build_qa/compiler-responsive/initial.log)及[新版构建日志](../../build_qa/compiler-responsive/optimized.log)。

在 VS 2022 x64 开发者 PowerShell 中从项目根目录复现。以下命令将新版重建到新目录。旧版计时在改动桌面实现前完成，新增两项测试当时预期失败。复现之前的实现需要保留原工作区修改。日志、构建注入和计时代码只保存在本地忽略目录，不随 Git 同步。

```powershell
$src = "$PWD/build_qa/compiler-responsive"
$qa = "$PWD/build_qa/compiler-responsive-repro".Replace('\','/')
if (Test-Path $qa) { throw "Use a fresh build_qa path" }
New-Item -ItemType Directory -Path $qa
Copy-Item "$src/latency.cpp","$src/instrument.cmake" $qa
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:LATENCY_TOOLS="F:/GoldSrc_AI_Map_Studio/build_release/publish-beta22/verified-final/GAMS-0.1.0-beta.22-win-x64/compiler-toolsets"
cmake -S . -B "$qa" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON -DCMAKE_PROJECT_GoldSrcAIMapStudio_INCLUDE="$qa/instrument.cmake"
cmake --build $qa --target gams_ui_tests gams_tests latency_output gams -j 10
# Incremental desktop build
cmake --build $qa --target gams gams_ui_tests -j 7
foreach ($batch in 'green','confirm','native','workbench','services','extra','desktop','native-services','native-desktop') {
    if ($batch -eq 'native-services') {
        $env:GAMS_VIS_TEST_SDHLT=$env:GAMS_RUN_MAP_SDHLT=$env:GAMS_RESOURCE_QA_TOOLS=$env:GAMS_BRUSH_SDHLT="$env:LATENCY_TOOLS/sdhlt/tools"
        $env:GAMS_TEST_UNIFIED_HLTOOLS_DIR="$env:LATENCY_TOOLS/hltools"
        $env:GAMS_RESOURCE_QA_FAMILY="SDHLT"
        $env:GAMS_BRUSH_GRID="$PWD/build_qa/brush_stress/grid_36608.map"
    }
    $exe = if ($batch -in 'services','native-services','extra') {'gams_tests'} else {'gams_ui_tests'}
    $filter = (Select-String -Path "$src/$batch.log" -Pattern '^Note: Google Test filter = ' | Select-Object -First 1).Line -replace '^Note: Google Test filter = ',''
    if (!$filter) { throw 'Missing filter' }
    $flags = @()
    if ($batch -eq 'extra') { $flags += '--gtest_also_run_disabled_tests' }
    & "$qa/$exe.exe" @flags "--gtest_filter=$filter" "--gtest_output=xml:$qa/$batch.xml" *> "$qa/$batch.log"
    if ($LASTEXITCODE) { throw $batch }
}
```

[最初的计时方法与日志字段](compiler-latency.md)仍适用。为兼容只插入一条记录的情况，本轮给计时副本增加历史插入数量与精确总数检查，单条插入时不要求首尾插入有时间差。两版压力测试都使用 `CompilerLatency.Output:CompilerLatency.History:CompilerLatency.Breakdown`。其中 `sync rows… set-html` 刻意直接渲染整表作对照，绕过了分页，不能用作优化后的用户操作耗时。

## 清理与交付

临时工程由 Qt 清理。另按[逐文件清单](../../build_qa/compiler-responsive/cleanup.csv)复核路径、重解析点、大小和占用后移除本轮 494 个构建中间文件与缓存，删除文件合计 569258231 字节（542.9 MiB，按文件长度统计），无清理失败。保留[当前测试版（已清理）](refine-1224.md#archive-compiler-responsive)、运行依赖、测试程序、源码、构建及测试日志、XML 和测量数据。未覆盖上一轮测试版或其他用户文件。
