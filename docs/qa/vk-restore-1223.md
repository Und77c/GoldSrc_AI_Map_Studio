# Vulkan 长时间最小化后的内存和恢复首帧

2026-12-23　·　[前一轮报告](vk-reuse-1223.md)　·　[本轮工作目录](../../build_qa/vk-restore-1223/)　·　[资源拆分实验](../../build_qa/vk-restore-1223/micro-summary.csv)

**结论**　原来持续增长的大头与交换链反复销毁时的命令缓冲区分配相关。常规清缓存无效，销毁 Qt 渲染器后主要增量才回落。新版用原对象调尺寸后，主要增长已大幅减少。实际程序仍有小幅波动，部分在静置后自行回收。未证明显存泄漏，也无法排除少量长期留存。

## 如何区分缓存与泄漏

上次只看到私有提交量在反复重建时增加。进程可能保留已释放的内存页，单看这个数无法判断是否有对象仍然存活。本轮另外调用 Windows GetProcessHeaps 和 HeapWalk，对各可枚举堆的 PROCESS_HEAP_ENTRY_BUSY 字节和块数求和。这个数只覆盖能枚举的在用堆块，不等于全部进程内存。另用 DXGI 按进程读取本地、非本地显存段。渲染走 Vulkan。

先隔离 [VulkanPresenter](../../apps/desktop/vulkan_presenter.h)，排除地图、动画、模拟、选中、窗口切换和输入。每个实验使用独立进程，相同 640 × 360 子窗口、场景颜色纹理和透明提示层，先热身后重复 600 次。差值取第 600 次和第 0 次提交后采样，单位为 MiB。每组恢复后本地显存差和系统句柄差均为零。

| 编号 | 每轮操作 | 私有提交量变化 | 在用堆变化 |
|---|---|---:|---:|
| 0 | 持续提交，复用全部资源 | 0.00 | +0.004 |
| 1 | 删除子窗口及整套显示资源，重新建立 | +14.99 | +13.271 |
| 2 | 保留子窗口，重新建立显示资源 | +14.86 | +13.271 |
| 3 | 只销毁再建立交换链，保留管线和兼容的渲染通道 | +14.49 | +12.943 |
| 4 | 只重新创建显示管线和绑定 | +0.23 | +0.190 |
| 5 | 隐藏再显示原子窗口 | 0.00 | +0.004 |
| 7 | 保留交换链并在相同尺寸调用 createOrResize | +0.20 | +0.034 |
| 8 | 在原交换链上缩至 8 × 8 再还原 | +0.18 | +0.061 |
| 9 | 保留 C++ 交换链对象，调用 destroy 再创建底层资源 | +14.27 | +12.943 |
| 10 | 等待 GPU 完成，销毁交换链并要求 Qt 释放缓存 | +14.39 | +12.943 |

第 3 组在用堆读数从 26.87 增至 39.81 MiB。单独等待 GPU 完成后为 39.81 MiB，拆掉显示资源后为 39.52 MiB，调用 QRhi::releaseCachedResources 后仍为 39.52 MiB。第 9 和第 10 组复现相似增量。普通窗口显隐和仅重建绘图管线都不能解释这个量级。这个缓存清理接口只覆盖部分 Qt 资源。

## 分开销毁 Qt 渲染器和 Vulkan 设备

第二组使用 GAMS 的 createViewportRayDevice 创建共享 Vulkan 设备，再交给 Qt QRhi 使用。这样可以在移除 QRhi 后继续持有同一设备。每种路径单独运行 2,000 轮。下表展示在用堆，单位为 MiB。

| 路径 | 第 0 轮 | 第 2,000 轮 | 清缓存后 | 关闭 QRhi 后，设备仍在 | 关闭设备后 |
|---|---:|---:|---:|---:|---:|
| [保持显示](../../build_qa/vk-restore-1223/device0.csv) | 108.30 | 108.31 | 108.02 | 106.27 | 34.22 |
| [销毁并重建交换链](../../build_qa/vk-restore-1223/device3.csv) | 107.50 | 150.63 | 150.33 | 105.56 | 33.51 |
| [缩小再还原](../../build_qa/vk-restore-1223/device8.csv) | 107.51 | 107.70 | 107.41 | 105.66 | 33.61 |

重建路径每 500 轮增加约 10.78 MiB，持续到第 2,000 轮，没有看到趋稳。关闭 QRhi 后，和同样关闭 QRhi 的对照组已相差不到 1 MiB。主要增量表现为跟随渲染器生命周期的内存滞留，使用期间有类似泄漏的线性增长。它没有被普通缓存清理回收，也没有一直留到进程退出。未逐个跟踪所有分配调用栈和指针可达性，无法证明具体责任在驱动或 Qt 内部哪一笔分配。

缩小路径的在用堆仍有 0.192 MiB 增量，约为重建路径 43.123 MiB 增量的 0.45%。这个比例只适用于上述独立实验，不能直接当作整机或整个 GAMS 的内存节省比例。

### 跟踪命令缓冲区和小块

另用相同的共享设备创建方式各跑 1,000 轮，每轮只记提交前 QRhi 暴露的 Vulkan 主命令缓冲区句柄，结束后去重。堆块按单块字节数统计数量变化。日志列出相比热身后变化超过 500 块的尺寸。句柄不同不能单独证明资源泄漏，也不能把相同句柄当成没有底层重分配的证明。

| 操作 | 不同命令缓冲区句柄 | 仍在使用的 48 字节块变化 |
|---|---:|---:|
| [持续提交](../../build_qa/vk-restore-1223/audit0.log) | 2 | 未超过记录阈值 |
| [每轮销毁交换链](../../build_qa/vk-restore-1223/audit3.log) | 1,000 | +1,000 |
| [每轮缩小再还原](../../build_qa/vk-restore-1223/audit8.log) | 1 | +2,000 |

销毁路径还出现多个各增加约 1,000 块的尺寸，最大一类每块 6,552 字节。运行 QRhi 清理回调后仍在，销毁 QRhi 后这些大类回落到阈值以内。旧路径每次重建的额外开销与命令缓冲区反复分配高度相关，未直接记录底层的每次分配和释放。

另一方面，缩小路径每轮两次调尺寸，对应增加两个 48 字节块。在释放 QRhi、共享设备、Vulkan 实例和窗口的最后一个采样点，这个尺寸的块数比热身后仍多 1,938。采样时 QApplication 和进程仍在，按尺寸统计不能确认是原来哪几个对象。这里有小额持续留存的嫌疑，尚不能判定为永久泄漏。按每轮 96 字节估算，240 轮约为 22.5 KiB，该估算不能解释编辑器中全部变化。

## 实现

[MapViewport](../../apps/desktop/map_editor.cpp) 仍在最小化时暂停动画和行走。约 2 秒后若顶层窗口还在最小化，通过 [WalkGpu](../../apps/desktop/walk_gpu.cpp) 和 [BrushVulkan](../../apps/desktop/brush_vulkan.cpp) 请求收缩显示资源。VulkanPresenter 隐藏子窗口，释放 CPU 端提示图，缩小至 8 × 8 逻辑像素，在原对象上调用 createOrResize。保留绘图管线、绑定及可复用的纹理。恢复时 prepare 按当前几何尺寸和像素密度调整，再获取下一帧。缩小失败则走完整释放路径。显式隐藏、切换文档及原生表面失效的清理保留。

F5 恢复时立即请求绘制当前位置，同时启动原有模拟计时器，跳过后台经过的模拟时间。新增检查要求短最小化保持原尺寸，长最小化时隐藏并缩小，恢复后原窗口重新可见且尺寸正确，最终主动隐藏时销毁。[改前失败](../../build_qa/vk-restore-1223/red.xml)　·　[改后通过](../../build_qa/vk-restore-1223/green.xml)

## 整个编辑器的 90 轮前后对照

[对照结果](../../build_qa/vk-restore-1223/comparison.txt)　·　[改动前逐轮响应](../../build_qa/vk-restore-1223/coldBase/cycles.csv)　·　[改动后逐轮响应](../../build_qa/vk-restore-1223/coldAfter/cycles.csv)　·　[改动前资源](../../build_qa/vk-restore-1223/coldBase/memory.csv)　·　[改动后资源](../../build_qa/vk-restore-1223/coldAfter/memory.csv)

各用一个全新进程跑 30 次 350 毫秒、30 次 2.6 秒、30 次 350 毫秒的最小化。恢复后立即按 W 180 毫秒，松开 50 毫秒后按 R 复位，再等 180 毫秒采样。首帧和移动帧均从请求恢复开始，计到 Vulkan 提交返回。移动帧要求行走位置已经变化，未测显示器实际扫描输出。表中单位为毫秒，P95 按升序的第 95 百分位向上取整。

| 组别 | 首帧中位数，旧 → 新 | 首帧 P95，旧 → 新 | 移动帧中位数，旧 → 新 | 移动帧 P95，旧 → 新 |
|---|---:|---:|---:|---:|
| 350 毫秒，第 1 组 | 21.09 → 11.42 | 23.08 → 13.31 | 22.06 → 24.58 | 26.58 → 27.25 |
| 2.6 秒 | 17.28 → 12.72 | 19.08 → 14.21 | 30.63 → 26.05 | 35.08 → 28.39 |
| 350 毫秒，第 2 组 | 21.81 → 11.39 | 23.20 → 12.66 | 22.26 → 24.66 | 26.00 → 26.56 |

2.6 秒这组中，旧版销毁并重建了 30 次显示窗口、管线和提示纹理。新版完成 30 次缩小和 30 次还原，以上对象重建次数为 0。停留末尾本地显存从旧版 81.42 变为 81.67 MiB，恢复后均为 105.73 MiB。私有提交量的头尾各 5 次复位后中位数，旧版为 439.17 → 439.77 MiB，新版为 438.35 → 438.22 MiB。第 40 至 60 轮间，[旧版在用堆](../../build_qa/vk-restore-1223/coldBase/heap.csv)增加 0.859 MiB，[新版](../../build_qa/vk-restore-1223/coldAfter/heap.csv)增加 0.082 MiB。

快速最小化后的第一帧现在更早出现，所在帧的姿态通常还没有变化。两组快速恢复至移动帧的中位时间分别增加约 2.52 和 2.40 毫秒。这是本次提前请求首帧后测到的取舍。

## 31 分 3 秒单进程长测

[交互曲线](../../build_qa/vk-restore-1223/trends.html)　·　[逐轮数据](../../build_qa/vk-restore-1223/responses.csv)　·　[耗时分位数](../../build_qa/vk-restore-1223/latency.csv)　·　[资源与显存](../../build_qa/vk-restore-1223/series/memory.csv)　·　[堆采样](../../build_qa/vk-restore-1223/series/heap.csv)　·　[分段核对](../../build_qa/vk-restore-1223/long.txt)

前 222 轮沿用上一轮的 100 次切窗、100 次最小化、两次长时间静置和 20 次前台对照。随后连续最小化 2.6 秒再恢复，共 240 轮。每次按 W 420 毫秒，松开后等 200 毫秒，按 R 后等 450 毫秒。下表单位为毫秒。

| 操作 | 次数 | 首帧中位数 | 首帧 P95 | 最慢首帧 | 移动帧中位数 | 最慢移动帧 |
|---|---:|---:|---:|---:|---:|---:|
| 保持前台 | 20 | 4.98 | 7.85 | 8.57 | 5.82 | 11.41 |
| 切窗 1.2 秒 | 100 | 13.27 | 14.47 | 15.17 | 24.08 | 28.22 |
| 最小化 1.2 秒 | 100 | 11.15 | 12.41 | 13.33 | 23.71 | 26.66 |
| 后台 5 分钟 | 1 | 16.26 | — | 16.26 | 27.11 | 27.11 |
| 最小化 3 分钟 | 1 | 17.88 | — | 17.88 | 35.81 | 35.81 |
| 连续最小化 2.6 秒 | 240 | 12.77 | 14.03 | 19.82 | 26.00 | 32.94 |

共校验 23,051 个移动时段的提交时间戳、2,328 组进程采样、3,726 组系统采样、46 次堆遍历。离开 250 毫秒后均无后台提交，角色没有漂移，全部恢复为直接显示，按键均生效。热身后记录 241 次缩小和 241 次恢复尺寸，没有再创建显示窗口、显示管线或提示纹理。整卡最高温度 44 ℃。

前 200 次快速操作复位后，头尾各 20 轮私有提交量中位数为 440.20 → 439.98 MiB。连续后台 5 分钟的头尾各 30 次采样为 439.98 → 439.73 MiB。连续最小化 3 分钟为 436.07 → 435.71 MiB。

**连续 240 次超过时限的恢复仍有小幅内存增长。** 头尾各 20 轮复位后私有提交量中位数为 439.98 → 440.82 MiB，增加约 0.84 MiB。每 10 轮采样的在用堆从第 230 轮到 460 轮增加约 1.14 MiB。这两个数有重叠，不能相加。每次缩小后本地显存为 81.67 MiB，恢复后为 105.73 MiB，未出现逐轮上涨。连续测试首尾各 40 次的首帧中位数为 12.85 和 12.57 毫秒，没有越来越慢。

### 关闭详细日志的复测

[独立进程读数](../../build_qa/vk-restore-1223/plain-results.txt)　·　[堆块统计](../../build_qa/vk-restore-1223/plain/heap.csv)　·　[进程内存和显存](../../build_qa/vk-restore-1223/plain/memory.csv)

关闭 GAMS_VIEW_TRACE、GAMS_INTERACTION_TRACE 和 GAMS_PRESENT_TRACE，改用视口绘制事件、子窗口尺寸和是否直接显示来检查。此组没有采集逐帧提交时间，表内依赖跟踪日志的计数列不作判断依据。先测 15 次 350 毫秒最小化，再测 60 次 2.6 秒最小化。主窗口下 Qt 对象数在每次记录复位状态时均为 2,793。60 次超时恢复的私有提交量头尾各 10 次中位数为 416.29 → 416.08 MiB，在用堆从第 20 轮到第 75 轮仍增加约 0.16 MiB。

随后最小化 3 秒让显示资源完成收缩，再保持 90 秒。期间绘制事件计数保持 9,929，在用堆从 183.09 降至 182.37 MiB。重新激活 1 秒后在用堆为 183.12 MiB，比最小化前的 183.50 MiB 低 0.37 MiB。主动隐藏后窗口销毁，在用堆继续降至 179.39 MiB。结果说明存在可回收部分，同时不能据此认定长测的每一个新增块都已释放。不同进程的初始值不直接相减。

## 条件与复现

Windows x64，Ryzen 5 5600X，RTX 5070，驱动 576.88，MSVC 2022，Qt 6.8.1，C++20，CMake Release，GoogleTest。起点为 3c8c9b9c 及工作区原有改动，保留原文件和偏好。仅在独立 build_qa 内构建。整窗验证使用临时设置、合成 4,168 个固体与 70 个动画模型。窗口 1916 × 1040，F5 视口 1320 × 747，原生分辨率，直接显示，关限帧和省电。写入旧 opengl 偏好后核实 [Vulkan 与实际显卡](../../build_qa/vk-restore-1223/series/run.log)。切换对象为单独的 Qt 顶层窗口。未启动游戏或服务器，未使用真实地图。

[8 项专项测试通过](../../build_qa/vk-restore-1223/targeted.xml)。覆盖旧渲染设置、跨地图及 F5、原生显示与回退、静置恢复、帧率统计和节拍、BSP 后台暂停。测试目录没有名称含 OpenGL 的模块。未运行全量回归，未打包或发布。未覆盖多显示器、不同缩放、设备丢失、其他驱动或通宵运行。交互图表用 Node 验证三个指标和 462 个位置，未做浏览器人工验图。

使用[构建脚本](../../build_qa/vk-restore-1223/build.cmd)和[专项目标](../../build_qa/vk-restore-1223/soak.cmake)。独立测试使用从改动前版本截取的 [Presenter 副本](../../build_qa/vk-restore-1223/probe.h)切换资源处理方式，分别见[普通设备](../../build_qa/vk-restore-1223/probe.cpp)、[共享设备](../../build_qa/vk-restore-1223/device.cpp)和[命令缓冲区跟踪](../../build_qa/vk-restore-1223/audit.cpp)。整窗测试直接链接 GAMS 的 gams_ui，见[90 轮](../../build_qa/vk-restore-1223/cold.cpp)、[长测](../../build_qa/vk-restore-1223/soak.cpp)、[关闭详细日志](../../build_qa/vk-restore-1223/plain.cpp)和[系统监测](../../build_qa/vk-restore-1223/monitor.py)。堆遍历只放在复位后采样，避开按键和恢复计时。

下列命令从项目根目录运行。改前和改后分别使用对应源码。重测时另建 QA 目录，调整 build.cmd 里的目录名并沿用本轮专项目标和测试源，避免覆盖原数据。采样器拒绝覆盖已有目录。

~~~powershell
$b='build_qa/vk-restore-1223'
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:PATH="$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_SCALE_FACTOR=1
$env:QT_FORCE_STDERR_LOGGING=1
& "$b/build.cmd" gams_ui gtest
& "$b/build.cmd" gams_probe gams_cold gams_soak
foreach($k in 0,1,2,3,4,5,7,8,9,10) { & "$b/gams_probe.exe" $k 600 > "$b/micro$k.csv" 2> "$b/micro$k.log" }
python -B "$b/monitor.py" coldBase
& "$b/gams_soak.exe" --gtest_filter=ViewPerformance.VulkanIdleAndResume
# 完成改动后
& "$b/build.cmd" gams_soak gams_cold
& "$b/gams_soak.exe" --gtest_filter=ViewPerformance.VulkanIdleAndResume
python -B "$b/monitor.py" pilotA
& "$b/build.cmd" gams_soak gams_cold gams gams_ui_tests
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.VulkanNativePresentationAndFallback:ViewPerformance.VulkanIdleAndResume:BspWorkspace.VulkanAnimatedViewSleepsInBackgroundAndResumes:ViewPerformance.WalkDeadlinesRetainFractionalRefreshAndRespectCaps:EditorLayoutTest.WalkKeepsRenderingAtRestWithoutAnimatedSurfaces:EditorLayoutTest.WalkFpsCountsFreshFramesAndResetsBetweenSessions"
python -B "$b/monitor.py" coldAfter
& "$b/build.cmd" gams_device
foreach($k in 0,3,8) { & "$b/gams_device.exe" $k 2000 > "$b/device$k.csv" 2> "$b/device$k.log" }
python -B "$b/micro_stats.py"
python -B "$b/monitor.py" series
python -B "$b/results.py" coldBase coldAfter series
python -B "$b/analyze.py" --check
python -B "$b/chart.py"
node "$b/check.cjs"
& "$b/build.cmd" gams_audit gams_plain
foreach($k in 0,3,8) { & "$b/gams_audit.exe" $k 1000 > "$b/audit$k.csv" 2> "$b/audit$k.log" }
python -B "$b/plain_monitor.py" plain
python -B "$b/plain_stats.py"
~~~

## 清理

测试进程已退出，保留测试版、依赖、专项程序、脚本、原始读数及日志。合成地图由 Qt 临时目录自动清除。

按[本轮清单](../../build_qa/vk-restore-1223/cleanup.csv)检查实际路径和文件占用后，逐项清除 485 个编译中间文件与缓存，按删除前文件长度合计 642,604,506 字节（612.84 MiB）。清单内文件无残留。未统计 Qt 自动删除的临时文件。
