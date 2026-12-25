# F3 详细记录专项 · 2026-12-22

[Windows x64 测试版（已清理）](refine-1224.md#archive-f3-trace-1221) · [7 项测试](../../build_qa/f3-trace-1221/deps-test.xml) · [计时汇总](../../build_qa/f3-trace-1221/results.txt) · [慢帧和前一项操作](../../build_qa/f3-trace-1221/slow.txt) · [合成场景记录样例](../../build_qa/f3-trace-1221/evidence/trace-20261222-002559-6db1ac87.jsonl)

## 怎样使用

在要分析的 MAP 3D 视口或 BSP 视口按 F3，勾选「详细记录（测试版）」，点「开始记录」。重现问题，卡顿时可点「标记卡顿」。再操作几秒，点「停止记录」或关闭 F3 面板。打开记录目录，找面板所示的 `trace-日期-时间-编号.jsonl`。这是程序旁的本地文件，无需再导出 CSV 或 JSON。没有自动上传。每次录制单独保存，原文件保留。普通 F3 记录不会生成详细文件。

## 分析方法

- 先读首行 `session` 和末行 `summary`。一行一个 JSON 对象，`t_us` 是从开始记录起经过的微秒，`seq` 是界面线程的事件序号。后台监视器可独立写出带时间戳的 `ui_unresponsive`。异常退出时从最后一个完整行向前找。
- `summary.worst_frames` 按绘制耗时保留最慢 10 帧。按 `seq` 找到 `frame`，再用 `last_action` 关联此前的操作。查看前后几帧、`marker`、`key` 的按下与释放、`shortcut`、`pointer`、`action`、`revision` 和 `error`。前后相邻只能说明时间关系。操作起止用 `operation_begin.seq` 和 `operation_end.operation` 配对。耗时包括对话框等待，异步保存的 `pending` 表示请求已经交出，完成另记 `save_complete`。
- `frame` 是本次 F3 所属视口的一次绘制，含模式、工具、选区规模、相机、限帧和动画状态。其他视口绘制达到 16.67 ms 时单列 `slow_pane`。帧内分组有准备、渲染、顶点工具、其他绘制。MAP 计时覆盖 paintContents，BSP 覆盖 paintEvent。未单列的工作归入 `other_ms`。最大的分组为 `largest_stage`。这项定位还需要结合源码核对。
- `render` 只出现在有实际渲染数据的帧，包含 F3 的渲染、可见性、命令录制、收尾、点选、上传、读回、显存和图元等指标。子阶段可能重叠。GPU 计时是历史样本。复用图像、限帧跳过和失败不会沿用上次 GPU 指标。首个实绘帧的 `fps` 和 `render.interval_ms` 为空，其后用连续实绘完成时刻的间隔计算，不能代表显示器实际呈现帧率。
- `slow` 以本次绘制耗时达到 1000/30 ms 判断，`long_interval` 独立标记长间隔。静止、主动限帧、切换窗口也会产生长间隔。界面心跳每 50 ms 一次，间隔达到 200 ms 时可能出现 `ui_unresponsive` 和恢复后的 `ui_gap`。它们可以描述同一次停顿。后台记录当时的 `stage`，不能替代调用栈。系统休眠或调试暂停也会使心跳延迟。
- 默认只记视口操作键、方向键、功能键和命令组合，跳过自动重复、文本编辑控件和剪贴板内容。记录错误码，不记原始报错、路径、地图文本或截图。会保存相机坐标及设备信息，分享前可检查。当前覆盖打开项目、打开地图、保存、场景刷新、选择、复制粘贴、删除、撤销重做、模式和工具等主要操作，不能覆盖所有插件或后台错误。
- 后台线程约每 100 ms 或累计 128 条时处理队列。积压到 2,048 条时丢弃后续记录并统计，检查 `dropped` 和序号连续性。约 10 万条后面板自动停止。写盘失败会提示。没有断电保护，异常退出时最后一批数据可能丢失。

## 实测

Windows x64，MSVC 2022，Qt 6.8.1，C++20，Release，RTX 5070，Vulkan。起点 56a1d5b，暂存为空，[原有状态](../../build_qa/f3-trace-1221/base.txt)含 147 个已修改、96 个未跟踪文件，[差异统计](../../build_qa/f3-trace-1221/diff.txt)已保留。只使用仓库固定样例和临时合成数据。

[专项日志](../../build_qa/f3-trace-1221/deps-test.log)中 7 项全通过。包括关闭面板完成写入、正常停止后不再写入、普通模式默认关闭详细记录、MAP 线框和纹理切换、F5、BSP、操作键和鼠标、修订、手动标记、失败项目错误码、密码框排除、单次录制互斥、旧 OpenGL 偏好下实际使用 Vulkan 和普通 JSON 导出。模拟主线程停顿 420 ms，主线程仍在测试操作中时已能读到后台写出的阶段，恢复后产生心跳间隔。另模拟 48 ms 绘制，其中 45 ms 记作控制点绘制，用来检查慢帧分类。样例见 [MAP 和 F5](../../build_qa/f3-trace-1221/evidence/trace-20261222-002539-313ce958.jsonl)及 [BSP](../../build_qa/f3-trace-1221/evidence/trace-20261222-002540-c7a100a0.jsonl)。

大选区实窗使用 100% 缩放，窗口 1916 × 1040，视口 658 × 372，17,452 个固体、175 个点实体、70 个模型，开启顶点工具、动画和连线。每种模式 3 个独立进程，交替顺序为普通先、详细先、普通先。每次预热 4 步后转向 64 步，统计改变姿态和同步重绘的总耗时。P95 取升序第 ⌈0.95N⌉ 项。

| 记录方式 | 样本数 | 中位数 ms | P95 ms | 最大 ms |
|---|---:|---:|---:|---:|
| 普通 | 192 | 9.16 | 10.65 | 11.34 |
| 详细 | 192 | 9.43 | 10.70 | 12.63 |

本轮中位数相差 0.27 ms，P95 相差 0.05 ms。三轮详细文件共 584 次绘制，含首次切换、预热、额外事件及画面对照，序号连续，丢弃为 0，三个固定角度的控制点颜色位置摘要与普通记录一致。三轮分别捕获切到线框的 40.24、35.52、38.11 ms 和切回纹理的 83.28、79.47、82.50 ms。第一份日志中 `seq=176` 选择模式 6，`seq=178` 是纹理帧，渲染 82.07 ms、控制点 0.54 ms、世界上传 37,696,320 字节。可优先检查首次纹理渲染及其上传，但尚未分离上传本身的耗时。

## 构建和复现

在项目根目录的 VS 2022 x64 开发环境，使用新目录。首轮构建在还未包含完整 QaTrace 定义时失败，随后已补齐引用。一次[中途测试](../../build_qa/f3-trace-1221/second.log)出现两个内存分配异常。生成的 Ninja 中文依赖前缀乱码，旧 view_profiler 对象显示零个头文件依赖，未随 QaTrace 布局改变而重编。已在本轮独立构建中修正 Ninja 的前缀，重编所有直接使用相关头文件的翻译单元。[依赖核对](../../build_qa/f3-trace-1221/dependencies.log)显示 408 个依赖，包含 qa_trace.h。其他源码、编译器和全局环境未做依赖配置更改。新环境若使用本地化 MSVC，增量构建前确认 Ninja 识别到实际 /showIncludes 前缀。

[配置](../../build_qa/f3-trace-1221/config.log) · [最终构建](../../build_qa/f3-trace-1221/deps-build.log) · [启动检查](../../build_qa/f3-trace-1221/smoke.log) · [可执行文件摘要](../../build_qa/f3-trace-1221/hashes.txt)

```powershell
$qa='build_qa/f3-trace-1221'
$b='build_qa/f3-trace-repeat'
New-Item -ItemType Directory "$b/tmp" -ErrorAction Stop
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_SCALE_FACTOR='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON -DGAMS_QA_TRACE=ON
cmake --build $b -j 5 --target gams gams_ui_tests
& "$b/gams_ui_tests.exe" '--gtest_filter=QaTrace.*:EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording:EditorLayoutTest.PerformancePanelDistanceAndViewportLifecycle:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice' "--gtest_output=xml:$b/trace.xml"
$env:GAMS_WIRE_LINK_TIMING='vertex'
foreach($i in 1..3){
    foreach($mode in $(if($i -eq 2){'detail','normal'}else{'normal','detail'})){
        $env:GAMS_MEASURE_DETAILED_TRACE=if($mode -eq 'detail'){'1'}else{$null}
        $file="$b/$mode-$i.log"
        & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording' *> $file
        if($LASTEXITCODE){Get-Content $file -Tail 25;throw $file}
        "$mode $i"
        rg 'detail_path|switch_ns|wire samples|texture samples' $file
    }
}
python -B "$qa/stats.py"
python -B "$qa/slow.py"
```

最后两行复核本轮数据。测试日志中原始记录路径对应的样例已按同名移到 [evidence](../../build_qa/f3-trace-1221/evidence/)，避免与用户新录制的文件混淆。

**未验证**　没有实测真实地图、硬件死机、断电、磁盘写满、10 万条上限、x86 或其他显卡。未测其他语言的界面布局。没有据此估算真实地图帧率。仅做专项验证，不运行全量回归，不打包或发布。

## 清理

保留报告、原始计时、独立测试程序及同名记录样例后，按[本轮清单](../../build_qa/f3-trace-1221/cleanup.csv)删除编译中间文件和临时缓存 458 项，合计 584,060,718 字节（按文件长度合计约 557 MiB）。清理后测试版启动退出码为 0，使用目录自带依赖[复测界面停顿与 F3 线框切换](../../build_qa/f3-trace-1221/after-cleanup.log)均通过，记录目录中未遗留测试文件。
