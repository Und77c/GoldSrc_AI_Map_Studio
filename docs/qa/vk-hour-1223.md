# GAMS · Vulkan 小块内存留存与快速恢复

2026-12-23，Windows x64 测试版。接续[上次 31 分钟测试](vk-restore-1223.md)。本轮只改 MAP / F5 的资源收缩和 F5 恢复时的输入处理。

## 为什么每次缩小后还会多一点内存

Windows 的进程私有提交量包括空闲页。为分清在用内存和可复用空间，本轮用 GetProcessHeaps 和 HeapWalk 分别统计在用堆块总字节、块数和正好 48 字节的块数。每组在独立进程中热身，再做 1,000 轮。下表是结束时与热身后的差值。最后一列以同一热身点为基准，取释放设备、Vulkan 实例及宿主窗口后的读数，此时 QApplication 和进程仍在。

| 每轮操作 | 在用堆增加（字节） | 48 字节块增加数 | 拆除后块数差 |
|---|---:|---:|---:|
| 只查表面能力、格式和显示模式 | 0 | 0 | −50 |
| 只切换子窗口尺寸 | 1,792 | 0 | −50 |
| 直接创建新 Vulkan 交换链并销毁旧链 | 48,000 | 1,000 | +948 |
| 同上，指定分配回调 | 48,000 | 1,000 | +948 |
| 同上，停用两个 NVIDIA 隐式层 | 48,000 | 1,000 | +950 |
| Qt QRhi 在原尺寸调整一次 | 60,224 | 1,000 | +938 |
| Qt QRhi 缩小并还原 | 108,256 | 2,000 | +1,938 |

直接调用 vkCreateSwapchainKHR 和 vkDestroySwapchainKHR 时仍用 Qt 窗口和已有设备初始化代码，但没有地图绘制、QRhi 提帧或图像显示。单独换链即可复现。每 100 次增加 100 块，结束时句柄和进程本地显存净增均为零。换取函数地址的方式、查询图像、指定分配回调都没有消除增长。自定义回调未记录到 48 字节分配。先尝试 VK_LOADER_LAYERS_DISABLE 时日志仍显示两层已载入，因此另用仅对测试子进程有效的开关分别停用 NV_present 和 NV_optimus，并复核加载日志。

这是本机 Vulkan 交换链路径中**持续留存在用小块**的证据，普通空闲页缓存无法解释这组定量结果。按尺寸计数无法追踪单个指针或判断对象是否仍可达，也无法区分加载器、驱动和系统组件。不能认定是某一厂商驱动的永久泄漏，也不能据此解释整个应用的所有内存波动。

[17 组结果](../../build_qa/vk-hour-1223/isolation.csv) · [原生调用](../../build_qa/vk-hour-1223/native.h) · [堆采样](../../build_qa/vk-hour-1223/audit.cpp) · [原生逐段读数](../../build_qa/vk-hour-1223/audit12.csv) · [自定义分配日志](../../build_qa/vk-hour-1223/audit13.log) · [正常加载](../../build_qa/vk-hour-1223/layerNormal12.log) · [两层均停用](../../build_qa/vk-hour-1223/noBoth12.log)

## 两处改动

- 最小化仍立即暂停，通常约 2 秒后缩小显示图像。距上次成功收缩不足 30 秒时，把本次等待延长到约 5 秒。恢复即取消等待，失败、主动隐藏和关闭仍走完整释放路径。连续切换时用短暂保留显存换取更少的换链。较长时间的最小化仍会触发换链。
- Windows 恢复时有时在 10 毫秒模拟计时器回调前又发来一次重绘。旧逻辑会再显示一次原姿态。现在首帧仍立即请求，若随后重绘时有输入、画面无需更新、已到期且只积累一个模拟步，就先处理这一步并在本次绘制中提交。沿用原碰撞和插值路径，不补算后台时间，不提前模拟，不额外请求重绘。仅用于直接显示且由漫游控制帧率的情况。

[改动前收缩时机断言失败](../../build_qa/vk-hour-1223/red.xml) · [改动后 9 项专项通过](../../build_qa/vk-hour-1223/targeted.xml) · [恢复前跟踪](../../build_qa/vk-hour-1223/speedA/run.log) · [调整后跟踪](../../build_qa/vk-hour-1223/speedC/run.log)

## 快速恢复对照实测

每版单独启动，交错执行 60 次 350 毫秒、20 次 1.2 秒、6 次 2.6 秒最小化。恢复激活后立即按 W 180 毫秒，松开 50 毫秒后按 R，等待 180 毫秒。下表单位为毫秒，每格为中位数 / P95，P95 取升序第 95% 位向上取整。首帧计至 Vulkan 提交返回，首次移动取按键后行走位置已变化的第一帧提交返回。没有测显示器实际出光时间。

| 指标 | 优化前 | 优化后 |
|---|---:|---:|
| 350 毫秒，恢复至首帧 | 11.44 / 13.55 | 11.51 / 13.45 |
| 350 毫秒，恢复至首次移动 | 24.54 / 28.10 | 20.66 / 22.80 |
| 350 毫秒，按 W 至首次移动 | 18.03 / 20.08 | 14.07 / 15.58 |
| 1.2 秒，恢复至首次移动 | 23.97 / 25.82 | 20.24 / 20.96 |
| 2.6 秒，恢复至首次移动 | 26.91 / 32.16 | 21.66 / 23.65 |

快速恢复时首次移动中位数缩短 3.88 毫秒，P95 缩短 5.30 毫秒，首帧中位数增加 0.06 毫秒。只调整刷新请求或对齐显示时机的两次尝试仍约 24.25 毫秒，未采用。2.6 秒样本较少，收缩次数由 6 降至 2，包含资源复用与输入处理的共同影响。

[相同序列源码](../../build_qa/vk-hour-1223/cold.cpp) · [优化前](../../build_qa/vk-hour-1223/coldBase/cycles.csv) · [优化后](../../build_qa/vk-hour-1223/coldFinal/cycles.csv) · [四组对照](../../build_qa/vk-hour-1223/comparison.txt)

## 一小时实测

单进程从 14:58:31 到 15:58:46，含准备和退出共 3,615.5 秒。第 1,104 轮复位时计时 3,602.08 秒，另等 10 秒复查。每轮按 W 420 毫秒，松开等待 200 毫秒，按 R 后等 450 毫秒。四组各 270 次操作，另有 4 次长时间静置、20 次前台对照。全程没有重启或重置进程。

[交互曲线](../../build_qa/vk-hour-1223/trends.html) · [逐轮结果](../../build_qa/vk-hour-1223/responses.csv) · [计时汇总](../../build_qa/vk-hour-1223/latency.csv) · [时间戳校验](../../build_qa/vk-hour-1223/summary.txt) · [资源复用](../../build_qa/vk-hour-1223/lifetime.txt) · [堆变化](../../build_qa/vk-hour-1223/residual.txt)

| 操作 | 次数 | 首帧中位数 / P95（毫秒） | 恢复至首次移动中位数 / P95（毫秒） | 最慢首次移动（毫秒） |
|---|---:|---:|---:|---:|
| 保持前台 | 20 | 5.75 / 8.23 | 5.95 / 10.59 | 15.81 |
| 切窗 1.2 秒 | 200 | 13.21 / 14.16 | 20.35 / 21.72 | 23.07 |
| 最小化 350 毫秒 | 200 | 11.35 / 12.53 | 20.21 / 22.08 | 27.80 |
| 最小化 1.2 秒 | 200 | 11.48 / 12.67 | 20.21 / 22.24 | 24.36 |
| 最小化 2.6 秒 | 480 | 11.36 / 13.41 | 20.59 / 23.24 | 26.97 |
| 切到后台 300 秒 | 1 | 16.69 / — | 24.23 / — | 24.23 |
| 最小化 180、60、62 秒 | 3 | 15.96 / — | 26.92 / — | 32.90 |

快速恢复的四组首次移动中位数为 20.36、20.21、20.32、20.03 毫秒，未见越用越慢。快速恢复后按住 W 期间帧间隔中位数 8.26 毫秒，P95 为 9.57 毫秒。全部移动样本中最长帧间隔 21.46 毫秒。最慢首次移动出现在最小化 3 分钟后，32.90 毫秒。

核对了 55,641 个提交时间戳、5,016 组进程资源采样、7,230 组系统采样、119 次堆遍历。没有堆读取错误。离开窗口 250 毫秒后后台提交为 0，未发生位置漂移，所有移动均生效，全部恢复到 Vulkan 直接显示。4 次长静置避开头尾约 10 秒后，半秒采样的进程 CPU 中位数和 P95 均显示 0.0%，受采样精度限制。整卡最高温度 44 ℃。未测其他软件完成工作的耗时。

### 内存和显存

| 指标 | 第 30 轮 | 第 1,104 轮 | 变化 |
|---|---:|---:|---:|
| 私有提交量（MiB） | 439.57 | 441.77 | +2.19 |
| 工作集（MiB） | 428.59 | 382.99 | −45.60 |
| 可枚举在用堆（MiB） | 182.86 | 183.13 | +0.27 |
| 48 字节在用块数 | 10,310 | 10,428 | +118 |
| 本地显存（MiB） | 105.73 | 105.73 | 0 |
| 非本地显存（MiB） | 75.50 | 75.50 | 0 |

取启动阶段线程数回落后的第 30 轮为基准，同一出生点复位后读取，差值先计算再舍入。第 10 轮尚有 10,340 个同尺寸块，第 20 轮为 10,309 个。各口径有重叠，不能相加。单看 2.6 秒最小化，首尾各 20 轮私有提交量中位数为 440.13 → 441.77 MiB。

1. **有可回收的增长。** 前三组末在用堆分别为 184.69、184.67、184.66 MiB。静置后分别回落了 2.22、2.19、1.20 MiB，最后一轮长静置前后最近两次采样又回落 2.40 MiB。第 30 至 1,104 轮，堆区域提交量增加 2.40 MiB，可枚举空闲空间增加 1.40 MiB。内存页仍可留在进程中。具体缓存归属和其余约 0.27 MiB 在用堆差异没有逐块确认。
2. **小块留存仍在。** 同期记录 59 次缩小、59 次恢复尺寸，48 字节块净增 118 个，合计 5,664 字节。以第 30 轮为基准，115 个不同轮次采样中，块数增量与尺寸调整累计次数之差为 0 或 1。这个现象与独立实验一致，不能将全部 2.19 MiB 都算成此类泄漏。
3. **未看到显存持续增加。** 1,104 次复位时本地和非本地显存分别固定为 105.73 和 75.50 MiB，显示窗口、显示管线、提示纹理重建次数为 0。480 次连续最小化 2.6 秒，424 次复用，56 次缩小。复用时最小化末尾本地显存为 105.73 MiB，首次移动中位数 20.46 毫秒。缩小时显存为 81.67 MiB，首次移动中位数 22.44 毫秒。三次长最小化均收缩。连续操作中最长多保留约 3 秒、约 24.06 MiB 显存，数值取决于视口尺寸。

**估算**　若原固定 2 秒策略在全部 480 次都如期收缩，现策略减少 424 次收缩和 424 次还原，收缩次数约少 88.3%。按每次调整 48 字节推算，少留约 39.75 KiB。未用原策略另跑一小时，此为推算。已实际测量的前后对照见上表的 86 轮测试。

[实际运行日志](../../build_qa/vk-hour-1223/series/run.log) · [测试结果](../../build_qa/vk-hour-1223/series/test.xml) · [窗口与按键](../../build_qa/vk-hour-1223/series/cycles.csv) · [逐帧](../../build_qa/vk-hour-1223/series/frames.csv) · [内存与显存](../../build_qa/vk-hour-1223/series/memory.csv) · [堆](../../build_qa/vk-hour-1223/series/heap.csv) · [系统](../../build_qa/vk-hour-1223/series/system.csv)

## 条件与复现

起点为 3c8c9b9c 及当时工作区变更。Windows x64、Ryzen 5 5600X、RTX 5070、驱动 576.88、MSVC 2022、C++20、Qt 6.8.1、CMake Release、GoogleTest。使用临时设置和合成场景，4,168 个固体、70 个动画模型，窗口 1916 × 1040，F5 视口 1320 × 747，原生分辨率，关限帧、省电及鼠标视角跟随。写入旧 opengl 设置后核验实际使用 Vulkan 和 RTX 5070。切到另一个 Qt 顶层窗口，显存取 DXGI 当前进程数据。未使用真实地图或游戏，未做整套回归、打包、发布、其他驱动或整夜运行验证。

[测试版（已清理）](refine-1224.md#archive-vk-hour-1223) · [构建脚本](../../build_qa/vk-hour-1223/build.cmd) · [测试目标](../../build_qa/vk-hour-1223/soak.cmake) · [压力测试源码](../../build_qa/vk-hour-1223/soak.cpp) · [监测源码](../../build_qa/vk-hour-1223/monitor.py) · [分组检查](../../build_qa/vk-hour-1223/review.py) · [堆差值计算](../../build_qa/vk-hour-1223/residual.py)

本轮关键命令如下。在项目根目录执行，监测脚本要求新输出目录。复测请在独立 QA 工作区使用新目录，保留现有数据。原生探针的标准输出和标准错误分别存为对应编号的 CSV、日志。

```powershell
$b = 'build_qa/vk-hour-1223'
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_SCALE_FACTOR = '1'
& "$b/build.cmd" gams_audit gams_soak gams_cold gams gams_ui_tests
foreach ($id in 11,17,12,13,14,15,16,7,8) { & "$b/gams_audit.exe" $id 1000 }
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.VulkanNativePresentationAndFallback:ViewPerformance.VulkanIdleAndResume:BspWorkspace.VulkanAnimatedViewSleepsInBackgroundAndResumes:ViewPerformance.WalkDeadlinesRetainFractionalRefreshAndRespectCaps:EditorLayoutTest.WalkKeepsRenderingAtRestWithoutAnimatedSurfaces:EditorLayoutTest.WalkFpsCountsFreshFramesAndResetsBetweenSessions:ViewPerformance.WalkRestorePaintUsesOnlyOneDueStepWithInput"
python -B "$b/monitor.py" coldFinal
python -B "$b/monitor.py" pilotFinal
python -B "$b/monitor.py" series
python -B "$b/isolate.py"
python -B "$b/timing.py" coldBase coldImmediate coldAligned coldFinal
python -B "$b/analyze.py" --check
python -B "$b/review.py" --check
python -B "$b/residual.py"
python -B "$b/chart.py"
node "$b/check.cjs"
```

隐式层对照额外设置 VK_LOADER_DEBUG=layer，分别给探针进程设置 DISABLE_LAYER_NV_GR2608_1=1、DISABLE_LAYER_NV_OPTIMUS_1=1 或同时设置二者，核实加载日志。未改系统配置。图表脚本已校验 1,104 轮数据和三种指标切换，未人工逐点检查屏幕显示。

## 清理核验

保留测试版、专项源码、测试结果、曲线和测量日志。按[本轮文件清单](../../build_qa/vk-hour-1223/cleanup.csv)核实路径及占用，移除 490 个编译中间文件、缓存及临时诊断文件，按删除前文件长度合计 654,503,510 字节（624.18 MiB），清单内无残留。未计入自动清除的临时合成样例。原有报告及工作区改动均保留。
