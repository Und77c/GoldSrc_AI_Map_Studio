# Vulkan 动态模型共享顶点和地形筛选实测

2026-12-20。在[上轮多车压测](train-motion.md)的测试版基础上继续优化。本轮使用保留的上轮测试程序重跑基线，未沿用历史帧率。基线为 8d95164a8c7c8f0520dab058332994400e5768eb 加开工时的工作区改动。[初始状态](../../build_qa/motion3-1220/initial.txt)含 78 项修改、46 个未跟踪文件，无暂存。保留[差异统计](../../build_qa/motion3-1220/diff.txt)、[原代码](../../build_qa/motion3-1220/original)和[基线程序哈希](../../build_qa/motion3-1220/baseHash.txt)。

## 两轮合并实测

| 场景 | MDL 和 SPR 各有 | FPS 前 → 后 | 增幅 | 单帧中位 ms 前 → 后 | P95 ms 前 → 后 |
|---|---:|---:|---:|---:|---:|
| 多车 | 8,192 | 56.13 → 69.71 | 24.2% | 17.64 → 14.26 | 20.36 → 16.48 |
| 多车 | 16,384 | 37.91 → 46.49 | 22.7% | 25.99 → 21.12 | 31.26 → 25.51 |
| 原综合图 | 8,192 | 57.62 → 71.87 | 24.7% | 17.19 → 13.82 | 19.65 → 16.24 |
| 原综合图 | 16,384 | 38.59 → 47.37 | 22.8% | 25.65 → 20.72 | 30.13 → 25.28 |

[合并数据](../../build_qa/motion3-1220/totals.csv)、[分次结果](../../build_qa/motion3-1220/runs.csv)、[逐帧核对脚本](../../build_qa/motion3-1220/compare.py)。各轮 tag 对应[数据目录](../../build_qa/motion3-1220/)下同名子目录的 frames.csv 和 result.xml。多车高档见[旧版第一轮](../../build_qa/motion3-1220/baseFleet16/frames.csv)、[第二轮](../../build_qa/motion3-1220/baseFleet16b/frames.csv)、[新版第一轮](../../build_qa/motion3-1220/optFleet16/frames.csv)、[第二轮](../../build_qa/motion3-1220/optFleet16b/frames.csv)。四组共 2,880 个计时样本。同一步两版的画面摘要、可见模型数、三角形数、地图上传量和回读字节一致。每轮另对起点和第 0、45、90、135 步做 [PNG 哈希核对](../../build_qa/motion3-1220/images.csv)。未改变动画进度、贴图、可见距离或三角形数量。代表画面与[上轮第 45 步](../../build_qa/train-1220/optFleet16/step45.png)一致。

多车低档超过 16.67 ms 的帧从 290/360 降至 11/360，高档超过 33.33 ms 的帧从 4/360 降至 0/360。高档所有帧仍超过 16.67 ms。按 [HINT 和 VIS 排查流程](hint-vis.md)对照[最慢视点](../../build_qa/motion3-1220/slow.csv)。旧版高档两次最慢均为第 74 步，眼位 (5.20, −28.76, 68.24)，偏航 6.36°、俯仰 −3.60°。该步 16,217 个可见模型、22,899,560 个三角形，两次耗时从 35.80、37.58 降到 28.58、28.39 ms。新版最长一帧出现在第 14 步，第一轮 32.68 ms 慢于旧版同一步的 25.81 ms，第二轮该步 19.60 ms，单次波动原因未确认。合成 MAP 没有 BSP 叶区和 PVS，未做 HINT 切分。

## 分步验证

1. 六个风扇、两套皮肤的[新增 GoogleTest](../../tests/integration/view_performance.cpp)检查同一实例组中不同位置的动画、选中颜色、实体 ID、切图及上传量。优化前[首次均上传 228,096 字节](../../build_qa/motion3-1220/red.log)。[WalkGpu](../../apps/desktop/walk_gpu.cpp) 仅在常驻动画姿势首次创建时按绑定位置、骨骼、UV、纹理槽和着色合并重复角点，保留材质边界和绘制次序。[Vulkan 后端](../../apps/desktop/brush_vulkan.cpp)复用索引并传递正确的实例起点。96 到 262,144 个角点之外、合并后不省空间或无法常驻的模型沿用原路径。仅加这一项时[低档试跑](../../build_qa/motion3-1220/trialFleet8/frames.csv) 63.64 FPS，[高档试跑](../../build_qa/motion3-1220/trialFleet16/frames.csv) 42.98 FPS。[7 项定向测试](../../build_qa/motion3-1220/index.log)通过。
2. 地形按绘制顺序保存筛选字段，镜头移动时无需反复访问纹理名及分散的顶点列表。沿用原平面判定，不跨越动态批次合并。[7 项复测](../../build_qa/motion3-1220/planes.log)通过。单独开启 GAMS_PRESENT_TRACE 的高档诊断轮中，笔刷处理时间中位数 4.50 → 3.28 ms，提交与回读阶段 16.21 → 12.84 ms。[旧版](../../build_qa/motion3-1220/traceOldFleet16.csv)、[新版](../../build_qa/motion3-1220/traceNewFleet16.csv)与[分段记录](../../build_qa/motion3-1220/profile.log)仅供定位。分步试跑和诊断轮均未进入主表。
3. 多车高档的每帧模型相关上传中位数从 7,298,616 降至 5,270,226 字节，减少 27.8%。这个计数包含模型、实例和临时实体。每帧地图上传中位数仍为 1,038,264 字节。首次创建索引需计算和临时内存，固定地形需额外保存面信息。未测首帧收益、总内存变化或长时间运行。

## 条件与复现

Windows x64，Ryzen 5 5600X，RTX 5070，Vulkan 1920×1080，MSVC 2022，Qt 6.8.1，CMake Ninja Release。沿用原始地形与资源，重新生成的[83 个文件](../../build_qa/motion3-1220/scene.csv)和上轮大小及哈希相同。原图 38,818 个固体，多车图 38,968 个固体。多车图包含 16 列三节车、16 部电梯、16 对重合闪烁板、16 块循环箭头牌及动态水池，沿用原来的错相运动。两图都开动态模型、精灵、过滤、大缓存、纹理批处理与工具透明，关闭整图静态缓存，模型不限视距，地图视距 32,768。

每版每图独立进程正反顺序各一次，每轮预热后 180 步。t = 2° × 步号，眼位 (−16 + 40 sin t, 32 sin 2t, 64 + 8 sin t)，偏航 12 sin t 度，俯仰 4 sin 2t 度。模拟时间每步增加 1/30 秒。计时包含运动更新、渲染及每帧 8,294,400 字节同步回读，排除哈希与保存截图。FPS 用 360 除以累计实测秒数，P95 取第 342 个升序样本。原始时间计算增幅后再舍入。仅测编辑器合成场景，不推算真实游戏或实际显示器帧率。

[初始构建](../../build_qa/motion3-1220/build.log)、[索引构建](../../build_qa/motion3-1220/indexbuild.log)、[最终构建](../../build_qa/motion3-1220/planesbuild.log)采用[本机构建参数](../../build_qa/motion3-1220/build.cmd)。共享头文件使用方都已重新编译。重新构建时在项目 build_qa 下用独立新目录。复测旧版可使用上轮保留的 gams_ui_tests.exe，测试入口相同。Qt 部署工具提示缺少 .deps/translations/catalogs.json，未部署 Qt 自带翻译。未启动游戏、改动真实地图或打包。

在项目根目录运行以下命令。生成器依赖项目内已有的合成素材，输出目录必须是新的。以下为新版复测，旧版使用上轮测试程序并另选输出目录。主测进程和环境变量见[驱动脚本](../../build_qa/motion3-1220/bench.py)。

```powershell
$qa = "$PWD/build_qa/motion3-repeat"
$exe = "$PWD/build_qa/motion3-1220/gams_ui_tests.exe"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
python -B tools/performance/animated_world.py "$qa/scene" --fleet
$i = 0
foreach ($map in 'fleet16384','motion16384','fleet8192','motion8192','motion8192','fleet8192','motion16384','fleet16384') {
    $env:GAMS_ANIMATED_WORLD = "$qa/scene/$map.map"
    $env:GAMS_ANIMATED_OUTPUT = "$qa/run$($i++)"
    New-Item -ItemType Directory $env:GAMS_ANIMATED_OUTPUT -ErrorAction Stop
    & $exe '--gtest_filter=ViewPerformance.VulkanAnimatedWorldRoute'
    if ($LASTEXITCODE) { throw "Failed $map" }
}
$env:GAMS_ENDURANCE_CYCLES = '2'
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_TURBINE = "$PWD/build_qa/round12/turbine"
$env:GAMS_BOUNDARY_QA = '1'
& $exe '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:ViewPerformance.*Vulkan*:ViewPerformance.*Marker*:ViewPerformance.PointSampling*:VulkanPreview.*:VulkanCoplanar.*:VulkanMixedOverlap.*:VulkanToolTransparency.*:VulkanFaceSelection.*:PointPicking.*:WalkEntities.*:SoftwareOverlay.*-ViewPerformance.VulkanAnimatedWorldRoute'
$env:GAMS_ENDURANCE_EXACT = '1'
$env:GAMS_ENDURANCE_CYCLES = '1'
& $exe '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'
```

## 回归检查

[161 项相关 GoogleTest](../../build_qa/motion3-1220/regression.xml)全部通过，包含旧版 OpenGL 配置下仍使用 Vulkan、线框切换、F5、模型、精灵、重合面、纹理选择和点选。原有四项禁用，未跑全套。独立的 8,192 MDL 与 32,768 SPR 动画场景分别运行 384 帧。[基线](../../build_qa/motion3-1220/oldEndurance.log)与[新版](../../build_qa/motion3-1220/regression.log)的 12 张画面摘要和 32 次点选结果一致。点选中位数从 2.35 到 2.38 ms，P95 从 2.78 到 2.94 ms，样本有限，未观察到点选提速。见[核对日志](../../build_qa/motion3-1220/verify.log)。[额外 192 帧逐帧对照](../../build_qa/motion3-1220/exact.log)与关闭合批的 Vulkan 路径像素一致。保留[测试版（已清理）](refine-1224.md#archive-motion3-1220)和测试依赖。

## 清理核验

按[生成清单](../../build_qa/motion3-1220/manifest.csv)清理 83 个合成输入、110 张重复截图及编译中间件。编译器正常退出后重试了最初占用的 11 个文件。[最终删除清单](../../build_qa/motion3-1220/cleanup-final.csv)共 655 项，按删除前大小合计 1,129,948,141 字节（1,077.60 MiB），逐项复查无残留。按 SHA-256 对应到上轮保留的 18 张相同截图，见[对应表](../../build_qa/motion3-1220/captures.csv)。[清理后重新核对](../../build_qa/motion3-1220/recheck.log)得到相同结果。
