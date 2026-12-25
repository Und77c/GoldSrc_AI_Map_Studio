# MAP 大选区线框、动画模型和顶点工具 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-wire-deep-1221) · [专项结果](../../build_qa/wire-deep-1221/verified.xml) · [实窗计时](../../build_qa/wire-deep-1221/ui-fast.txt) · [渲染计时](../../build_qa/wire-deep-1221/fast-results.txt) · [原始日志目录](../../build_qa/wire-deep-1221/)

## 录屏和复现条件

QQ20261221-23256.mp4 约 22 秒时，F3 显示 4,363 个固体、175 个点实体、70 个模型，CPU render 33.74 ms。约 45 秒出现密集的顶点和中点。约 75 秒固体增至 17,452 个，CPU render 107.57 ms，当时显示 9 FPS，世界和模型上传分别为 10,129,920 和 13,460,632 字节。这些是录屏读数，不能与下面的合成测试直接比较。此处是 MAP 编辑器，没有编译后的 BSP 可见集供 HINT/VIS 检查。

起点 56a1d5b，暂存为空。[原有文件状态](../../build_qa/wire-deep-1221/base.txt)为 147 个已修改和 95 个未跟踪文件。[原有差异统计](../../build_qa/wire-deep-1221/diff.txt)已保留。基线含上一轮线框和 F3 修复。只使用合成场景和仓库中的固定模型、精灵样例。

Windows x64，MSVC 19.44，Ninja Release，Qt 6 Widgets，RTX 5070，Vulkan 离屏读回，Qt 合成。计时单位均为毫秒。P50 为中位数，P95 为升序第 ⌈0.95N⌉ 项。计时结果没有换算成显示器帧率。

## 编辑器窗口实测

窗口 1916 × 1040，100% 缩放下 3D 区为 658 × 372。合成 17,452 个方块和 175 个点实体，其中 70 个为动画风扇。开启连线、模型和纹理动画、大缓存、纹理批处理，模型距离不限。顶视图框选后启用顶点工具，按 F3 并开始记录，从纯色切至线框。视点在原点，俯仰为 0，视野参数为 73，水平角按相同顺序变化。每个版本独立运行三次，每次预热 4 步后记录 64 步。

| 版本与缩放 | 改变姿态并同步重绘 P50 / P95 | 加上处理 Qt 事件 P50 / P95 | 首次切换中位数 |
|---|---:|---:|---:|
| 原版 100% | 30.47 / 31.85 | 37.86 / 41.61 | 43.42 |
| 只改渲染器 100% | 25.31 / 26.63 | 27.60 / 30.42 | 42.17 |
| 最终版 100% | 8.50 / 9.61 | 10.81 / 12.64 | 42.13 |
| 原版 125% | 36.25 / 38.16 | 44.05 / 48.03 | 43.34 |
| 最终版 125% | 11.34 / 12.77 | 13.98 / 16.06 | 41.14 |

125% 时 3D 区为 588 × 344。仅在同一缩放内比较。同步重绘包含整个顶点图层，处理 Qt 事件还可能触发额外绘制。首次切换每组只有 3 个样本，100% 最终版分别为 36.75、42.13 和 43.35 ms。波动与改变量相近，**未证实首次切换有稳定提速**。明显收益出现在切换后连续转向。

100% 三次记录从线框到纹理分别为 156 → 185、156 → 191 和 154 → 186 个样本。F3 显示总计 70 个模型，最终观察角度可见 63 个。两档缩放下三个固定角度的控制点颜色位置与原版均一致。

## 单独测量 Vulkan 线框

3D 区为 671 × 368。按场景大小全选 4,363 或 17,452 个方块，其中一个持续脉动。175 个点实体中有 70 个动画模型，共 60 份模型资源。最前面放灯光和精灵。分别测试不显示连线和带两条跨越几何的连线，其中一条带箭头。相机每步转向并更新动画。每个版本每种规模 3 次独立运行，每个阶段预热 3 帧后记录 32 帧。计时包含 renderMapGpu 与图像读回，不含顶点工具、窗口重绘及摘要计算。

| 固体数 | 连线 | 原版 P50 / P95 | 优化 P50 / P95 |
|---:|---|---:|---:|
| 4,363 | 关 | 8.63 / 11.08 | 0.89 / 1.06 |
| 4,363 | 开 | 20.09 / 24.30 | 4.37 / 5.00 |
| 17,452 | 关 | 15.48 / 23.84 | 0.83 / 1.03 |
| 17,452 | 开 | 31.05 / 40.85 | 7.51 / 8.74 |

两个规模各 192 帧，与相应的原版固定序列比对，图像 SHA-256、线段数和可见模型数均一致。平均每帧世界上传分别从 1,256,544 和 5,026,176 字节降至 0，模型上传从 7,847,192 降至 848,837 字节。这些平均值不含预热和首次建缓存。

## 定位与处理

- [旧版小样例](../../build_qa/wire-deep-1221/red.log)中，动画推进后模型仍上传 259,208 字节，世界也反复上传。WalkGpu 保留相同姿态的顶点和线索引，灯光与精灵的临时数据排到常驻模型后面，绘制时保留原顺序。第一版改动让[动画停回零时刻](../../build_qa/wire-deep-1221/step1-small.log)多传 13,560 字节，现已分开保存静止和播放姿态。
- [闪烁复现](../../build_qa/wire-deep-1221/blink-red.log)显示每次明暗切换都会重传 2,880 字节。现在线框保留边的索引，在选区着色前去掉完全透明的区间。测试包括第一次绘制就隐藏、重新出现、相邻隐藏区间和丢弃文档。
- editor_render.cpp 的连线遮挡先用投影范围排除碰不到连线像素的物体，再分组检查剩余固体和动画模型。近裁剪面附近保留精确检查。独立深度区额外最多 16 MiB，GPU 命令在原线程提交。17,452 个固体带连线时，单独优化上传后的中位数仍有 18.48 ms，加入遮挡优化后为 7.96 ms，这两次中间测量各 32 帧。
- WalkGpu::wireBrush 初次建立线框时，用八个位置查找方块角点，并用一个 64 位整数记录前八个顶点之间已出现的边。角点坐标必须精确相等，否则继续找。新增测试比较落在同一位置槽的不同角点、超过八个顶点和反向重复边，结果与大固体的哈希表查重路径一致。
- MapViewport::drawVertexHandles 在透视图重建静止控制点时把连续的固体分给最多 8 个任务，各自在独立图层绘制，按地图顺序合并。额外图层合计最多 16 MiB。缩放时每组独立缓存控制点形状。拖动、局部修补、选中顶点或图层空间不足时沿用原路径。

## 验证和复现

[29 项 GoogleTest 专项](../../build_qa/wire-deep-1221/verified.log)通过。覆盖动画、闪烁、模型复用、连线遮挡与箭头、选点与顶点层次、F3 停止及 JSON 导出、旧 OpenGL 偏好下的 MAP 和 F5 仍选择 Vulkan。额外在 [100%](../../build_qa/wire-deep-1221/cold-gams_ui_tests-1.log)、[125%](../../build_qa/wire-deep-1221/fast-scaled-1.log)、[150%](../../build_qa/wire-deep-1221/verified-dpi-1.5.log)、[175%](../../build_qa/wire-deep-1221/verified-dpi-1.75.log)、[200%](../../build_qa/wire-deep-1221/verified-dpi-2.log) 均运行了大选区测试。在水平角 −8°、0°、7° 分别强制更换视角重建图层，对照单线程和多线程的白点、黄点、边框和边线颜色位置摘要，全部一致。F3 线段数均为 294,320，切回纹理后归零，记录按钮仍选中，样本数继续增加。

[配置](../../build_qa/wire-deep-1221/config.log)、[最初构建](../../build_qa/wire-deep-1221/build.log)、[最终构建](../../build_qa/wire-deep-1221/verified-build.log)、[启动检查](../../build_qa/wire-deep-1221/smoke.log)和[可执行文件摘要](../../build_qa/wire-deep-1221/hashes.txt)均保留。[线框查重构建](../../build_qa/wire-deep-1221/switch-build.log)后只追加了角点查重的测试。原版渲染测试为 control.exe，原版实窗测试 widget-old.exe 链接了本轮修改前的 editor_render、walk_gpu 和 map_editor 实现，测试代码与新版一致。widget-mid.exe 仅含渲染器改动。100% 组测完后只新增查重用例，再次编译测试程序。最终测试程序为 gams_ui_tests.exe。

在项目根目录用 VS 2022 x64 开发环境和新的目录复现。保留目录中的 verified.log 首行给出了本次专项筛选条件。

```powershell
$qa='build_qa/wire-deep-1221'
$b='build_qa/wire-deep-repeat'
New-Item -ItemType Directory "$b/tmp" -ErrorAction Stop
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_SCALE_FACTOR='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams gams_ui_tests
$filter=(Get-Content "$qa/verified.log" -First 1) -replace '^Note: Google Test filter = ',''
& "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$b/final.xml"
foreach ($size in 4363,17452) {
    $env:GAMS_WIRE_CROWD="$size"
    foreach ($i in 1..3) {
        & "$b/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.VulkanWireAnimatedCrowdWithLinksAndSelection' *> "$b/new-$size-$i.log"
    }
}
Remove-Item Env:GAMS_WIRE_CROWD
$env:GAMS_WIRE_LINK_TIMING='vertex'
foreach ($scale in '1','1.25','1.5','1.75','2') {
    $env:QT_SCALE_FACTOR=$scale
    foreach ($i in 1..3) {
        & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording' *> "$b/dpi-$scale-$i.log"
    }
}
Remove-Item Env:GAMS_WIRE_LINK_TIMING
python -B "$qa/stats.py" old step1 step2 new fast
python -B "$qa/ui-fast.py"
```

最后两行重新核算本轮保留日志。渲染对照使用 old/fast 加固体数和轮次，实窗使用 widget-old、widget-mid、cold-gams_ui_tests、scaled-old、fast-scaled 加轮次。另保留仅做 100% 并行优化时和优化方块查重前的中间数据。实窗的原版、仅渲染器和第一版图层优化交替测量，加入缩放支持后另测最终版和查重改动前的对照。125% 组先交替测量查重改动前的版本和原版，再单独测量最终版。

**未验证范围**　没有打开真实地图，没有测量用户原场景、显示器实际呈现间隔、鼠标点选延迟、x86 或其他显卡。未做全量回归，未打包发布。没有根据合成测试估算真实地图帧率。

## 清理核验

保存报告和数据后，按[清单](../../build_qa/wire-deep-1221/cleanup.csv)逐项核对并删除 467 个本轮生成文件，合计 640,484,603 字节（610.81 MiB，按已删除文件长度合计）。包括编译中间文件、两份中间测试程序及临时源码副本。保留本轮测试版、原版对照和用于区分渲染器与顶点图层开销的测试程序。清理后使用测试目录自带的运行库执行启动检查，退出码 0。[再次执行的 4 项专项](../../build_qa/wire-deep-1221/after-cleanup.log)通过，临时目录无残留文件。
