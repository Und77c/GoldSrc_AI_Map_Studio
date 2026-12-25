# Vulkan 大量动画移动与点选实测

2026-12-20。基线为 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 加开始时的工作区，已有 41 个文件修改、11 个未跟踪文件、暂存区为空。见[状态与差异统计](../../build_qa/vk-smooth-1220/baseline.txt)。保留已有改动，特别是纹理释放和路线分段测量。未打包或发布。

## 实测条件和结果

Windows x64，MSVC 2022，Qt 6.8.1，Ninja Release，GoogleTest 1.15.2，RTX 5070。复用[合成动画资源](dynamic-crowd.md)中 24 个 MDL 和 48 个 SPR，布置 8,192 个模型与 32,768 个精灵。固定 192 步的前后移动和左右转向，1920 × 1080 离屏绘制，每帧断言 Vulkan 且读回 8,294,400 字节。每版帧间隔与点选各跑 4 圈，关闭追踪。点选计时只含 `pickMapPoint`，每 12 步测一次，不含鼠标输入到屏幕显示的等待。

单位为毫秒，中位数在偶数样本时取中间两项平均，P95 取升序第 ⌈0.95 × N⌉ 项。[测量摘要](../../build_qa/vk-smooth-1220/summary.log)和[逐项比对](../../build_qa/vk-smooth-1220/final-compare.log)保留原值。

| 项目 | 每版样本 | 原中位数 | 新中位数 | 原 P95 | 新 P95 |
|---|---:|---:|---:|---:|---:|
| 完整路线帧间隔 | 767 | 9.1614 | 8.5849 | 10.3439 | 9.8672 |
| 第 0–63 步平移段 | 255 | 9.2448 | 8.7338 | 10.2859 | 10.6284 |
| 第 64–191 步转向段 | 512 | 8.9512 | 8.3141 | 10.3582 | 9.5849 |
| Vulkan 录制阶段 | 768 | 2.2202 | 1.7231 | 2.6505 | 2.1339 |
| GPU 时间戳有效帧 | 765 | 2.3628 | 2.3503 | 2.5246 | 2.5271 |
| 点选 | 64 | 1.8242 | 1.0684 | 2.2812 | 1.2640 |

首帧无前一帧，未计入间隔。两版计时路线均未出现大于 16.67 毫秒的间隔。全程帧间隔中位数缩短约 6.3%，点选中位数缩短约 41.4%。平移段 P95 增加 0.34 毫秒。GPU 自身绘制时间变化很小，主要差异在 CPU 录制阶段。四圈末帧的设备堆用量各自稳定在原版 365,080,576 字节和新版 351,055,872 字节。两版末帧纹理缓存均为 100,958,208 字节，纹理数均为 79。

- [帧间隔前](../../build_qa/vk-smooth-1220/before-frames.log)和[帧间隔后](../../build_qa/vk-smooth-1220/final-frames.log)不穿插点选或图像哈希。
- [点选前](../../build_qa/vk-smooth-1220/before-picks.log)和[点选后](../../build_qa/vk-smooth-1220/final-picks.log)的 64 个结果全部一致。另跑两圈[画面检查前](../../build_qa/vk-smooth-1220/before-verify.log)和[画面检查后](../../build_qa/vk-smooth-1220/final-verify.log)，12 对 SHA-256 与 32 对点选编号一致。各组路线逐帧比较可见模型、三角形、上传次数、纹理数、绘制次数和读回字节数均一致。
- [首次追踪](../../build_qa/vk-smooth-1220/before-trace.log)中，精灵投影中位数 1.407 毫秒，排序 0.478 毫秒。追踪包含计时和日志额外成本，不能和正式测速相加。[只复用帧号的点选](../../build_qa/vk-smooth-1220/projection-picks.log)改善小，改用并行筛选。另试过[按深度位排序](../../build_qa/vk-smooth-1220/radix-frames.log)，未观察到整体改善，已移除。分离顶点上传前的[中间版本](../../build_qa/vk-smooth-1220/after-frames.log)间隔中位数 9.2218 毫秒。

## 实现与约束

`BrushVulkan::render` 原本在同一缓冲中局部更新常驻模型和每帧重写的精灵。现在检查每个透明层是否恰好对应末尾的一个连续精灵顶点，满足条件时独立写入当前帧，绘制起点扣除前缀。遇到透明面、非连续顶点、数量超限或申请失败时沿用原路径。切换文档时释放缓冲。精灵顶点数据量不变。按 65,536 条 × 60 字节加 64 KiB 余量估算，独立缓冲的逻辑容量上限约 3.81 MiB，驱动实际分配可能不同。

`rasterizeMap` 保留各实例投影和混合方式，同一资源和速率的实例共享动画帧引用。点选达到[并行条件](../../apps/desktop/README.md#大量动态物体同时移动)时，各线程仅对自己的连续区间标记未命中。模型按当前动画姿势筛选，远距离方块、遮挡、透明像素和等深先后仍按原流程处理。

## 复现

在 VS 2022 x64 开发者 PowerShell 的项目根目录执行。基线与最终版使用同一测量代码，基线保留新增的分段追踪开关，正式计时关闭。对照版需要开始时的未提交代码。

```powershell
$b = 'build_qa/vk-smooth-1220'
New-Item -ItemType Directory -Force "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 6 --target gams_ui_tests gams
$env:GAMS_ENDURANCE_ASSETS = "$pwd/build_qa/round14/assets"
$env:GAMS_PRESENT_TRACE = $null
foreach ($mode in 'frames','picks','') {
    $env:GAMS_ENDURANCE_CYCLES = if ($mode) { '4' } else { '2' }
    $env:GAMS_ENDURANCE_MEASURE = $mode
    & "$b/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'
}
$env:GAMS_ENDURANCE_CYCLES = $null
$env:GAMS_ENDURANCE_MEASURE = $null
$env:GAMS_STRESS_DISCARD = '1'
& "$b/gams_ui_tests.exe" "--gtest_filter=ViewPerformance.*:Vulkan*.*:SoftwareOverlay.*:PointPicking.*:EditorWalkControls.*:WalkEntities.*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice" "--gtest_output=xml:$b/ui.xml"
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 验收和边界

[界面回归](../../build_qa/vk-smooth-1220/ui.log)及 [XML](../../build_qa/vk-smooth-1220/ui.xml) 记录 240 通过、17 个按需场景跳过，另有 5 项默认停用。三项[新增测试](../../build_qa/vk-smooth-1220/final-new.log)覆盖带标记前缀的 2,047 与 2,048 个精灵交替及文档释放、交错深度的动画混合与逐像素点选、模型距离切换和表面命中。旧 OpenGL 选项下 MAP 与 F5 仍使用 Vulkan，BSP 浏览相关测试通过。测试目录未发现文件名含 OpenGL 的模块。

跳过的项目中，动画路线已按上文单独运行，另用下列命令补跑两项。去重合计 243 项通过，14 项按需场景未跑，0 项失败。

```powershell
$env:GAMS_WASD_CSV = "$pwd/$b/flight.csv"
$env:GAMS_SOAK_SECONDS = '8'
& "$b/gams_ui_tests.exe" "--gtest_filter=ViewPerformance.PerspectiveKeyboardMotion:ViewPerformance.Round11SceneSwitchSoak"
```

[窗口测试](../../build_qa/vk-smooth-1220/flight.log)在 119.982 Hz、320 × 252 的 Vulkan 视口和 1,840 个合成笔刷上按 W 三次，每次两秒。移动后画面发生变化，复位后与[起点截图](../../build_qa/vk-smooth-1220/flight.csv.png)逐像素一致。[714 个重绘间隔和 30 次点击](../../build_qa/vk-smooth-1220/flight.csv)的中位数与 P95 分别为 8.295 / 9.451 毫秒、0.222 / 0.321 毫秒。另在 8 秒中切换 4,523 个小场景，共绘制 36,184 帧。两项只测了新版，不用于估算提速。

[测试版（已清理）](refine-1224.md#archive-vk-smooth-1220)脱离开发环境的 Qt 路径后[启动自检](../../build_qa/vk-smooth-1220/smoke.log)退出码为 0。未验证真实地图、x86、窗口直出帧间隔、完整输入延迟、长期显存增长和发布包。未启动游戏或 HLDS。未改动真实地图。

## 清理

先保存本报告及日志，再按[本轮清单](../../build_qa/vk-smooth-1220/rebuildable.csv)核对路径、父目录、文件大小和占用，逐项删除 449 个可重建的编译文件、临时缓存与重复输出。核实清单中剩余文件为 0。文件长度合计 546,269,045 字节（520.96 MiB），未测磁盘分配单元变化。保留测试版、依赖、原始测量、日志、截图和测试源码。[清理后启动自检](../../build_qa/vk-smooth-1220/smoke-clean.log)退出码为 0，主程序 SHA-256 未变。[最终状态](../../build_qa/vk-smooth-1220/final-status.txt)与基线对比未丢失原有改动，暂存区为空，`git diff --check` 通过。
