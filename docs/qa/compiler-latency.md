# 编译器操作与窗口响应实测

本机测试日期为 2026-12-19。基线为 main 的 `8d95164a8c7c8f0520dab058332994400e5768eb`，包含[原有工作区改动](../../build_qa/compiler-latency/baseline.log)，未暂存修改 68 项，未跟踪 33 项，暂存区为空。只测试，未改主程序和编译器。

**结果显示和历史刷新有明显卡顿。** 用两套现有编译器编译小房间时，F9 的窗口响应间隔最长 20.9 毫秒。用模拟工具集中输出 2000 条警告时，编译结束显示报告约停 1 秒，重新打开同一报告也会停。历史达到约 1000 条时，即使新任务没有警告，收尾也会停约半秒。

## 怎样读数据

Windows x64、Ryzen 5 5600X、RTX 5070、MSVC 19.44、Qt 6.8.1、C++20、GoogleTest 1.15.2，Ninja Release。窗口为 Windows Qt 平台 1440 × 900，测试工程和偏好设置隔离。所有数字均为本机实测，单位毫秒。没有估算优化收益。

- 每种主要操作跑 3 次。任务总时长从触发到窗口退出忙碌状态，包含后台执行。窗口主线程放置 5 ms 精确定时器，循环处理事件并休眠 1 ms，结束后再看 80 ms。每轮取最长回调间隔，表中给出三轮的中位数及最大值。它含计时周期和系统调度开销，能反映长停顿，不能等同于鼠标延迟或渲染帧间隔。
- 同步操作单独用 QElapsedTimer 测到函数返回，打开弹窗测到第一个零延迟回调，自动确认或关闭。未计人手操作和最终屏幕呈现。不同场景的历史数量不同，不用来推断大地图比小地图快。
- 原始日志中 `job` 后依次是场景、轮次、操作、入口耗时、运行中最长事件处理、完成时事件处理、完成后最长事件处理、总时长、间隔数、间隔 P95、最长间隔、取消到完成耗时（-1 表示未取消）、问题数、历史数和控制台块数。`sync` 记录同步时长，`phases` 记录打开报告到正文变化、首个问题插入、处理返回三个时间点。

## 真实编译器

使用项目内 Beta 22 x64 已有 SDHLT 1.2.0 和 HLTools 1.26.0，线程设置为 2。只复制合成的 `tests/fixtures/room/room.map` 和 grid.wad 到临时工程。两套工具各 3 次检测、3 次工作台磁盘编译、3 次 F9，12 次四阶段编译均成功。每轮 F9 检查 BSP 大小和输入文件未变。[原始计时](../../build_qa/compiler-latency/native.log)与 [SDHLT 日志示例](../../build_qa/compiler-latency/sdhlt0.log)、[HLTools 日志示例](../../build_qa/compiler-latency/hltools0.log)均保留，同目录有三轮日志及 JSON 清单。

|工具和操作|总耗时中位数|最长间隔中位数|间隔最大值|
|---|---:|---:|---:|
|SDHLT 检测|552.3|7.9|7.9|
|SDHLT 磁盘编译|892.9|12.1|14.1|
|SDHLT F9|896.2|16.1|20.9|
|HLTools 检测|832.4|7.6|7.6|
|HLTools 磁盘编译|1242.0|12.0|14.5|
|HLTools F9|1280.5|20.1|20.2|

首次 SDHLT 检测总长 2111 ms，同轮最长窗口间隔 7.9 ms。等待任务期间窗口仍可处理事件。

## 工作台、F9 与异常路径

以下使用模拟编译器，测试实际窗口和任务管理逻辑。[原始计时](../../build_qa/compiler-latency/latency.log)包含逐次数据。

|操作|三轮中的最大窗口间隔，按操作顺序|
|---|---|
|检测、磁盘、草稿、快照、按历史重跑、检查 BSP|7.9、31.4、30.5、33.8、31.6、12.7|
|单独运行 CSG、BSP、VIS、RAD|23.3、30.7、33.2、34.2|
|按 F9 方案、F9、仅可见对象（无隐藏物）|32.4、34.3、36.2|
|失败、取消、超时、重试|27.2、32.4、33.8、37.9|
|12000 个固体，磁盘、草稿、F9、仅可见、重跑|14.8、17.1、22.6、20.8、19.3|

模拟挂起时，从发出取消到任务结束为 35.8–49.7 ms。普通房间同步打开配置最多 46.4 ms，打开后取消 F9 的弹窗出现时间最多 9.7 ms，Shift+F9 选项打开 12.7 ms、保存返回 16.6 ms。普通和专家模式切换、参数、方案、文件复制对话框、报告导出、恢复、错误定位及可见性和纹理比较入口均有覆盖，比较入口只测打开。正常历史报告 15 次最多 24.9 ms。查看快照从小房间最多 8.4 ms 增至 6838138 字节合成地图的 76.8 ms，后者中位数 74.1 ms。

## 压力测试与定位

在临时模拟 CSG 中集中输出普通日志或不同警告。下表的重开报告为同步耗时，其他两列为窗口间隔。

|内容|最长间隔中位数|间隔最大值|重开报告中位数|
|---|---:|---:|---:|
|1000 行普通日志|12.1|12.1|10.9|
|40000 行普通日志，约 3.12 MB|52.0|55.0|90.2|
|250 条警告|128.9|130.2|128.2|
|2000 条警告，约 120 KB 日志|1033.4|1042.9|1046.0|

40000 行时打开阶段日志最多 61.2 ms，切换最多 73.7 ms。2000 条警告时后台运行期间单次处理事件最多 8.0 ms，完成回调所在的一轮事件处理达 1042.8 ms。实际重开报告最长 1055.8 ms。

[分步首测](../../build_qa/compiler-latency/breakdown.log)和[独立复测](../../build_qa/compiler-latency/confirm.log)分别控制问题数与历史数。下表采用复测，每档三轮中位数。问题和历史是两个独立实验。

|合成问题数|打开报告耗时|实际历史数|编译结束时最长窗口间隔|
|---:|---:|---:|---:|
|10|10.5|2–4|8.1|
|100|51.6|105–107|59.9|
|250|119.5|258–260|144.6|
|1000|471.1|511–513|282.0|
|2000|984.0|1014–1016|563.1|

1. [Window::refreshReportLabels](../../apps/desktop/window.cpp) 在主线程将 [Report::html](../../services/qa/qa.cpp) 生成的表格传给 QTextBrowser。复测 2000 条时，单独读取 JSON 并生成 HTML 中位数 7.4 ms，单独 setHtml 为 958.7 ms。打开历史时首条问题插入已到 973.2 ms。首测单独 setHtml 中位数 948.1 ms，含一次 1653.2 ms 的高值，保留该样本。建议先显示摘要，详细问题分页或按需显示。
2. Window::listHistory 清空列表后逐个目录读 manifest.json 并创建列表项。复制 1000 份清单后，首测最长间隔中位数 573.7 ms，复测 563.1 ms，复测首尾两条插入之间为 526.5–548.1 ms。建议只追加新记录，旧记录在后台读取并分批显示。未实施或验证这些优化。

## 回归与限制

[服务测试](../../build_qa/compiler-latency/services.log)通过 123、跳过 5，[桌面测试](../../build_qa/compiler-latency/desktop.log)通过 78、跳过 9。设置本机工具路径后[服务补测](../../build_qa/compiler-latency/native-services.log)通过 2、[桌面补测](../../build_qa/compiler-latency/native-desktop.log)通过 14，含重复。6 个窗口专项用例全部通过，另单独运行了默认禁用的[固体预检和稠密可见集计时](../../build_qa/compiler-latency/extra.log)，2 个通过。按同目录 XML 的套件名和用例名去重，共 **219 个通过，0 个失败，4 个仍跳过**。通过表示功能断言成立，未设置性能合格线。

功能回归覆盖命令参数、方案与执行顺序、增量和重新打光、外部资源、故障与泄漏诊断、历史比较、快照、旧 OpenGL 设置下的 Vulkan 选择等。部分服务测试输出 Qt 应用目录警告，未触发失败。缺少可用 VHLT，未验证以下用例。

- CompilerBuild.PackagesExternalTexturesWhenResumingAfterCSG
- CompilerBuild.DuplicateWadTexturesFollowMapOrderOnResume
- CompilerFixture.CounterStrikeSingleStageVhltOnSdhltRoom
- MapEditor.ImportsImageAndEmbedsUsedTexturesThroughF9

没有运行游戏或 HLDS、操作真实地图、下载或替换编译器、打包或发布。未验证真实大型地图满负载、所有参数组合、启动游戏链路或用户录像中的纹理选择延迟。此处无法据此判断纹理工具的卡顿原因。

## 复现与留存

在项目根目录使用 VS 2022 x64 开发者 PowerShell。首次构建使用 build_qa/compiler-latency，之后增量构建加入专项用例和模拟输出目标。以下在新的空目录复现最终版本。保留[专项源码](../../build_qa/compiler-latency/latency.cpp)、[构建注入文件](../../build_qa/compiler-latency/instrument.cmake)和[构建日志](../../build_qa/compiler-latency/full-build.log)。build_qa 为本机忽略目录，证据不随 Git 同步。

```powershell
$src = "$PWD/build_qa/compiler-latency"
$qa = "$PWD/build_qa/compiler-latency-repro".Replace('\','/')
if (Test-Path $qa) { throw "Use an empty new build_qa path" }
New-Item -Type Directory -Path $qa
Copy-Item "$src/latency.cpp","$src/instrument.cmake" $qa
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:LATENCY_TOOLS="F:/GoldSrc_AI_Map_Studio/build_release/publish-beta22/verified-final/GAMS-0.1.0-beta.22-win-x64/compiler-toolsets"
cmake -S . -B "$qa" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON -DCMAKE_PROJECT_GoldSrcAIMapStudio_INCLUDE="$qa/instrument.cmake"
cmake --build $qa --target gams_ui_tests gams_tests latency_output -j 10
foreach ($batch in 'services','desktop','latency','native','breakdown','confirm','extra','native-services','native-desktop') {
    if ($batch -eq 'native-services') {
        $env:GAMS_VIS_TEST_SDHLT=$env:GAMS_RUN_MAP_SDHLT=$env:GAMS_RESOURCE_QA_TOOLS=$env:GAMS_BRUSH_SDHLT="$env:LATENCY_TOOLS/sdhlt/tools"
        $env:GAMS_TEST_UNIFIED_HLTOOLS_DIR="$env:LATENCY_TOOLS/hltools"
        $env:GAMS_RESOURCE_QA_FAMILY="SDHLT"
        $env:GAMS_BRUSH_GRID="$PWD/build_qa/brush_stress/grid_36608.map"
    }
    $exe = if ($batch -in 'services','native-services','extra') {'gams_tests'} else {'gams_ui_tests'}
    $filter = (Select-String -Path "$src/$batch.log" -Pattern '^Note: Google Test filter = ' | Select-Object -First 1).Line -replace '^Note: Google Test filter = ',''
    if ($batch -eq 'latency') { $filter='CompilerLatency.Workbench:CompilerLatency.Large:CompilerLatency.Output:CompilerLatency.History' }
    if (!$filter) { throw "Missing filter" }
    $flags = @()
    if ($batch -eq 'extra') { $flags += '--gtest_also_run_disabled_tests' }
    & "$qa/$exe.exe" @flags "--gtest_filter=$filter" "--gtest_output=xml:$qa/$batch.xml" *> "$qa/$batch.log"
    if ($LASTEXITCODE) { throw $batch }
}
```

额外服务测试读取已有合成网格 grid_36608.map 的副本。初次运行服务和桌面功能回归可并行，计时批次单独执行。临时合成工程由 QTemporaryDir 回收。保留测试程序、运行依赖、测试源码、日志、XML、原生编译清单及[本轮中间文件清单](../../build_qa/compiler-latency/cleanup.csv)。

清理前检查目录和重解析点，按清单逐个核对路径、大小和占用。清理后确认 505 个本轮编译中间文件与临时缓存已移除，文件长度合计 567383848 字节（541.1 MiB，未测文件系统实际分配量），无删除失败。18 个本地引用均可读取。Git 状态对比基线仅增加本报告，原有修改仍在，暂存区为空，`git diff --check` 通过。
