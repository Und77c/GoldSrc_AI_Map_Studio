# Vulkan 最小化时的资源复用

2026-12-23　·　[上次长测](vk-long-1223.md)　·　[本次测试目录](../../build_qa/vk-reuse-1223/)　·　[分组对照](../../build_qa/vk-reuse-1223/compare.txt)

## 定位

前后台切换时，[ViewportActivity](../../apps/desktop/viewport_activity.h) 会暂停自动绘制。旧版最小化还会触发 [MapViewport::hideEvent](../../apps/desktop/map_editor.cpp)，调用 stopPresentation，将显示目标置空。[VulkanPresenter::configure](../../apps/desktop/vulkan_presenter.h) 发现父窗口改变后调用 reset，释放管线、资源绑定、提示纹理、交换链和渲染通道描述，删除原生子窗口。恢复时 prepare 需要重新创建它们。原生窗口销毁和恢复后的显存读数都表明，旧版确实在释放显示资源。

现在只在系统因顶层窗口最小化而隐藏正在直接显示的视口时，保留原有的一套资源，约 2 秒后仍未显示就拆除。重新显示时取消定时器。显式隐藏、切换文档等原有停止路径也会取消定时器。父窗口变化、底层表面销毁、交换链过期时的安全处理保持原样。代价是快速最小化期间多保留了实测约 24.31 MiB 本地显存，期间暂停自动绘制。

[专项测试](../../tests/integration/terrain_motion.cpp) 在恢复后用 QPointer 核对原窗口身份，并继续等待超过原定时器的时限，再检查长时间最小化后对象销毁、重建和移动。[改动前失败](../../build_qa/vk-reuse-1223/red.log)　·　[改动后通过](../../build_qa/vk-reuse-1223/green.xml)

## 两次 180 轮对照

两个进程依次使用相同的合成场景、设置、窗口尺寸和动作。每组 30 轮，依次为前台、切窗、最小化、切窗、最小化、前台。每次停留 350 毫秒，恢复后按 W 180 毫秒，松开后再等待 50 毫秒，按 R 回到起点，等待 180 毫秒采样。组内内存变化取头尾各 5 次复位后进程私有提交量的中位数之差，单位为 MiB。

| 操作 | 旧版私有内存变化 | 新版私有内存变化 | 旧版重建次数 | 新版重建次数 |
|---|---:|---:|---:|---:|
| 前台 1 | -0.76 | -0.76 | 0 | 0 |
| 切窗 1 | -1.03 | -1.02 | 0 | 0 |
| 最小化 1 | +1.44 | -0.13 | 30 | 0 |
| 切窗 2 | +0.72 | +0.72 | 0 | 0 |
| 最小化 2 | +1.56 | 0.00 | 30 | 0 |
| 前台 2 | -0.12 | -0.08 | 0 | 0 |

全程头尾各 20 次复位后私有提交量中位数，旧版 438.86 → 441.50 MiB，新版 440.18 → 439.83 MiB。60 次最小化从请求恢复到首个位置变化帧，旧版中位数 31.31 毫秒、P95 为 34.95 毫秒，新版分别为 22.20 和 24.77 毫秒。普通切窗中位数 21.49 → 21.44 毫秒。

重建次数按热身后 Qt 平台表面创建、销毁以及交换链创建或调整、显示管线创建、提示层纹理创建五项分别计数。本表这五项每组数值均相等。其他带跟踪的资源创建在首组预热后没有再增加。旧版快速最小化时本地显存降到 81.42 MiB，新版保留在 105.73 MiB，恢复后均为 105.73 MiB。

[旧版资源](../../build_qa/vk-reuse-1223/compareBase/memory.csv)　·　[旧版响应](../../build_qa/vk-reuse-1223/compareBase/cycles.csv)　·　[新版资源](../../build_qa/vk-reuse-1223/compareReuse/memory.csv)　·　[新版响应](../../build_qa/vk-reuse-1223/compareReuse/cycles.csv)

## 同一进程 16 分 19 秒长测

[交互曲线](../../build_qa/vk-reuse-1223/trends.html)　·　[资源原始记录](../../build_qa/vk-reuse-1223/series/memory.csv)　·　[内存分段](../../build_qa/vk-reuse-1223/memory-trend.csv)　·　[响应汇总](../../build_qa/vk-reuse-1223/latency.csv)　·　[逐次响应](../../build_qa/vk-reuse-1223/responses.csv)　·　[校验结果](../../build_qa/vk-reuse-1223/summary.txt)

沿用上轮操作序列，交替进行 100 次普通切窗和 100 次最小化，各停留 1.2 秒。中间插入 5 分钟后台和 3 分钟最小化。开始和结束各 10 次前台对照。每轮恢复后按 W 420 毫秒，松开后等待 200 毫秒，按 R 后等待 450 毫秒。共核对 222 轮、10,930 个移动时段的提交时间戳、1,368 组进程采样和 1,957 组系统采样。长测与上一轮操作相同，本轮还开启了交换链跟踪，因此归因优先使用上面的同配置对照。

| 取样 | 私有提交量 MiB | 工作集 MiB | 本地显存 MiB |
|---|---:|---:|---:|
| 200 轮复位后，头尾各 20 次中位数 | 440.58 → 440.37 | 428.83 → 380.94 | 105.73 → 105.73 |
| 后台头尾各 30 个样本中位数 | 440.37 → 440.11 | 428.72 → 411.34 | 105.73 → 105.73 |
| 持续最小化头尾各 30 个样本中位数 | 436.40 → 436.03 | 411.68 → 380.66 | 81.42 → 81.42 |

上轮快速操作头尾私有提交量差为 +3.97 MiB，本轮为 -0.21 MiB。200 轮复位后本地显存最小和最大值相同，非本地段保持 75.50 MiB，句柄中位数从 1,279 变为 1,269。GDI 对象在第 126 轮从 28 变为 31，之后一直是 31。当时没有重建显示资源，这 3 个对象的来源未定位。两种内存指标不能相加，工作集下降也不能全部算作程序主动释放的内存。

约 1.25 秒时显示窗口还在，约 2.25 秒时已销毁，本地显存降到 81.42 MiB。热身后仅此次长最小化出现了 1 次销毁与恢复重建。所有离开窗口的轮次从第 250 毫秒起至恢复均无新提交。角色位置没有漂移，恢复后均保持 Vulkan 直接显示并能移动。

下表为请求返回至 Vulkan 提交返回的耗时，单位为毫秒。移动帧要求角色位置已经变化。P95 使用升序第 95 百分位向上取整。未测量显示器真正亮出画面的时间。

| 操作 | 次数 | 首帧中位数 | 移动帧中位数 | 移动帧 P95 | 最慢移动帧 |
|---|---:|---:|---:|---:|---:|
| 保持前台 | 20 | 5.66 | 5.92 | 16.27 | 16.76 |
| 普通切窗 | 100 | 21.53 | 21.53 | 24.24 | 39.15 |
| 快速最小化 | 100 | 21.25 | 21.25 | 24.11 | 32.51 |
| 后台 5 分钟 | 1 | 24.88 | 24.88 | — | 24.88 |
| 最小化 3 分钟 | 1 | 19.83 | 36.15 | — | 36.15 |

上轮快速最小化的移动帧中位数及 P95 分别为 30.26 和 33.61 毫秒，本轮分别减少约 30% 和 28%。首帧中位数从 17.60 增至 21.25 毫秒。普通切窗移动帧 P95 从 22.37 增至 24.24 毫秒，第 132 轮有一次 39.15 毫秒的等待。没有一轮移动帧超过 50 毫秒。各轮恢复后的移动期间，相邻帧间隔最长 16.33 毫秒。无法凭一次对照判定普通切窗或纯首帧耗时变化的原因。

## 超过释放时限后反复恢复

[90 轮资源计数](../../build_qa/vk-reuse-1223/cold/memory.csv)　·　[响应数据](../../build_qa/vk-reuse-1223/cold/cycles.csv)　·　[分组校验](../../build_qa/vk-reuse-1223/cold-stats.txt)

另起一个新版进程，按相同的移动和复位流程连做三组。每组比较头尾各 5 次复位读数的中位数。只比较该进程自身变化。

| 最小化停留 | 重建 | 私有提交量 MiB | 停留末尾本地显存 MiB | 移动帧中位数 / P95 毫秒 |
|---|---:|---:|---:|---:|
| 350 毫秒 × 30 | 0 | 417.38 → 416.62 | 105.73 | 23.03 / 26.81 |
| 2.6 秒 × 30 | 30 | 415.59 → 416.61 | 81.42 | 30.15 / 33.81 |
| 350 毫秒 × 30 | 0 | 416.61 → 416.53 | 105.73 | 21.65 / 24.67 |

30 次超时均销毁原表面并在恢复时重建，所有 90 轮恢复后的本地显存均为 105.73 MiB。中间一组私有提交量增加约 1.02 MiB，最后一组减少 0.08 MiB。中间组开始时进程还有句柄和内存下降，组末与上组末几乎相同，不能将组内差值当成泄漏量或外推为每小时增长。结合旧版对照，反复重建是私有内存增长的一个可复现因素，快速恢复时已避免这部分开销。连续多次超过时限仍可能出现小幅上升。未发现本地显存逐次累积。

## 方法与复现

本地基线 3c8c9b9c，保留工作区原有修改。Windows x64，MSVC 2022，C++20，Qt 6.8.1，CMake Release，GoogleTest。Ryzen 5 5600X，RTX 5070，驱动 576.88。使用独立测试目录和临时偏好，保留旧 opengl 设置并核实 [F5 实际使用 Vulkan](../../build_qa/vk-reuse-1223/series/run.log)。合成 4,168 个固体和 70 个动画模型，窗口 1916 × 1040，F5 视口 1320 × 747，原生分辨率，开启直接显示，关闭省电与限帧。使用另一个 Qt 顶层窗口模拟切走。没有启动游戏、编译真实地图、打包或更新正式程序。

用 GetProcessMemoryInfo 读取进程私有提交和工作集，DXGI QueryVideoMemoryInfo 查询本进程在显卡本地和非本地段的占用。DXGI 仅做计量。整卡采样包含其他应用，未用来判断单进程显存增长。仅在窗口活动时能取得新一帧的 Vulkan 堆读数，静置时以前述进程采样为准。未逐笔跟踪驱动内部、Qt 或分配器的堆栈，不能断定每笔私有内存的归属，亦不能排除数小时以上才出现的问题。

[构建脚本](../../build_qa/vk-reuse-1223/build.cmd)　·　[测试目标](../../build_qa/vk-reuse-1223/soak.cmake)　·　[分组脚本](../../build_qa/vk-reuse-1223/contrast.cpp)　·　[长测脚本](../../build_qa/vk-reuse-1223/soak.cpp)　·　[超时复测](../../build_qa/vk-reuse-1223/cold.cpp)　·　[采样器](../../build_qa/vk-reuse-1223/monitor.py)

下面列出本轮命令。在项目根目录运行，复测时用新的输出名并同步调整分析脚本，采样器会拒绝覆盖已有数据。改动前版本使用相同的测试源码和原有 hideEvent。仅运行指定专项测试。

~~~powershell
$b='build_qa/vk-reuse-1223'
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:PATH="$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_SCALE_FACTOR=1
$env:QT_FORCE_STDERR_LOGGING=1
& "$b/build.cmd" gams_ui gtest
& "$b/build.cmd" gams_contrast gams_soak
& "$b/gams_soak.exe" --gtest_filter=ViewPerformance.VulkanIdleAndResume
python -B "$b/monitor.py" compareBase
# 修改 MapViewport 后
& "$b/build.cmd" gams_soak gams_contrast gams
& "$b/gams_soak.exe" --gtest_filter=ViewPerformance.VulkanIdleAndResume
python -B "$b/monitor.py" compareReuse
python -B "$b/monitor.py" series
python -B "$b/counts.py" compareBase compareReuse series
python -B "$b/analyze.py" --check
python -B "$b/chart.py"
node "$b/check.cjs"
& "$b/build.cmd" gams_cold gams_ui_tests
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.VulkanNativePresentationAndFallback:ViewPerformance.VulkanIdleAndResume:BspWorkspace.VulkanAnimatedViewSleepsInBackgroundAndResumes"
python -B "$b/monitor.py" cold
python -B "$b/cold_stats.py"
~~~

[5 项专项验证全部通过](../../build_qa/vk-reuse-1223/targeted.xml)，包含直接显示回退、旧 OpenGL 偏好、地图切换及 F5、BSP 后台恢复。测试版目录未发现名称含 OpenGL 的模块。图表脚本用 Node 校验三种指标和 222 个位置，未进行浏览器人工验图。未覆盖多屏切换、设备丢失、其他显卡、真实地图或通宵运行。没有运行全量回归。

## 清理

测试进程均已退出。保留本轮测试程序、必要依赖、脚本、日志和测量数据，合成地图由 Qt 临时目录自动清除。

按[本轮文件清单](../../build_qa/vk-reuse-1223/cleanup.csv)逐个核对路径、占用和删除结果，已清除 481 个编译中间文件和缓存，按文件长度计 640,597,832 字节（610.92 MiB）。清单中无残留。未计入 Qt 自行删除的临时文件。
