# Vulkan 综合移动压测与 60 帧目标

## 最高负载五轮实测

同一张 fleet16384.map，16,384 个动态 MDL 和 16,384 个动态 SPR 同时运行。前两轮与下表共用，再交替追加三轮，每版共 900 个计时样本。平均帧率提高 54.4%。新版 897 帧（99.67%）在 1/60 秒内完成，追加三轮全部达标。五轮仍有 3 帧超时，未做到每帧都高于 60 FPS。

| 版本 | 平均 FPS | 中位数 ms | P95 ms | P99 ms | 最慢 ms | 超时帧 |
|---|---:|---:|---:|---:|---:|---:|
| 本轮优化前 | 46.33 | 21.40 | 25.34 | 27.47 | 30.82 | 900/900 |
| 优化后 | 71.55 | 13.93 | 15.68 | 16.33 | 18.57 | 3/900 |

[五轮汇总](../../build_qa/motion4-1220/heavy.csv)、[每轮结果](../../build_qa/motion4-1220/heavy.log)、[逐个慢帧的视点和耗时](../../build_qa/motion4-1220/heavy_slow.csv)。新版每轮平均 70.87 至 72.36 FPS。第 1、68、76 步各出现一次超时，没有一个视点在五轮中反复超时。未确认偶发慢帧的原因。高档五轮连同其余三组各两轮，共 3,960 个计时样本。所有对应步的画面摘要、三角形数、可见模型数和回读字节一致。

追加轮命令为 `python -B "$qa/bench.py" baseFleet16c optFleet16c optFleet16d baseFleet16d baseFleet16e optFleet16e`，然后运行 `python -B "$qa/heavy.py"`。见[五轮核对脚本](../../build_qa/motion4-1220/heavy.py)。脚本按所在目录读取场景、旧版 before.exe 和新版 gams_ui_tests.exe。复测时可将脚本与对应测试程序放到独立的新 QA 目录，旧版使用下文哈希匹配的测试程序。

## 四组同图实测

| 场景 | 动态 MDL 和 SPR 各有 | 平均 FPS 前 → 后 | 提升 | 帧时中位数 ms 前 → 后 | P95 ms 前 → 后 | 超过 1/60 秒的帧数前 → 后 |
|---|---:|---:|---:|---:|---:|---:|
| 多车 | 16,384 | 46.27 → 72.09 | 55.8% | 21.50 → 13.77 | 25.44 → 15.70 | 360 → 3 |
| 多车 | 8,192 | 70.94 → 106.80 | 50.6% | 13.97 → 9.26 | 16.19 → 10.46 | 10 → 0 |
| 原综合图 | 16,384 | 47.47 → 75.52 | 59.1% | 20.74 → 13.12 | 25.12 → 14.94 | 360 → 6 |
| 原综合图 | 8,192 | 71.23 → 108.77 | 52.7% | 13.80 → 8.94 | 16.89 → 10.73 | 21 → 1 |

每格每版 360 帧。见[汇总](../../build_qa/motion4-1220/totals.csv)、[每次结果](../../build_qa/motion4-1220/runs.csv)、[80 张截图的哈希](../../build_qa/motion4-1220/images.csv)。四组计时共 2,880 帧，同一步的画面摘要、可见模型数、三角形数、地图上传量和回读量全部一致。[数据目录](../../build_qa/motion4-1220/)内每个标签的同名子目录存放 frames.csv 和 result.xml。多车高档可对照[旧版一](../../build_qa/motion4-1220/baseFleet16/frames.csv)、[旧版二](../../build_qa/motion4-1220/baseFleet16b/frames.csv)、[新版一](../../build_qa/motion4-1220/optFleet16/frames.csv)、[新版二](../../build_qa/motion4-1220/optFleet16b/frames.csv)。[第 45 步画面](../../build_qa/train-1220/optFleet16/step45.png)与本轮相同。

按 [HINT 与 VIS 排查流程](hint-vis.md)检查[最慢视点](../../build_qa/motion4-1220/slow.csv)。多车高档旧版第 74 步两轮为 29.23、29.26 ms，新版为 14.71、15.73 ms。前两轮旧版最长一帧在第 101 步，29.92 ms，新版同一步为 13.98、13.49 ms。新版第 68 步首轮为 18.57 ms，第二轮为 13.63 ms。另两帧分别是第二轮第 1 步 17.12 ms 和第 76 步 16.71 ms。测试直接读取合成 MAP，没有 BSP 叶区和 PVS，未改动遮挡或 HINT。

## 改动与证据

- [常驻模型](../../apps/desktop/walk_gpu.cpp)逐帧按真实姿势计算包围盒，按行检查是否互相分离。在已确认彼此分开的连续区间内，将相同材质和姿势的模型交给一次实例绘制。保留原始实例变换、选中色和编号。重叠或无法确认时分段。512 个交错皮肤的模型[原来要提交 512 次](../../build_qa/motion4-1220/red.log)，现在测试要求不超过 8 次，同时核对画面和点选图。仅优化模型后[试跑 49.26 FPS](../../build_qa/motion4-1220/trialFleet16/frames.csv)。
- [Vulkan 贴图上传](../../apps/desktop/brush_vulkan.cpp)将常用小帧放到共享贴图的不同格子，只上传有变化的格子。[着色器](../../apps/desktop/brush_vulkan.frag)按原尺寸和纹理坐标取色，保留原透明顺序。32 张动画帧[曾占用 33 张纹理](../../build_qa/motion4-1220/redAtlas.log)，现在含默认白图最多两张。增加并行投影和共享贴图后[试跑 61.54 FPS](../../build_qa/motion4-1220/atlasFleet16/frames.csv)。每页占 16 MiB，逐页计入原缓存上限。仅在符合条件的大场景中启用，部分填满的页会有未用空间。
- [编辑器](../../apps/desktop/editor_render.cpp)在处理不透明地形时并行准备已常驻的模型，遇到需要创建 GPU 资源的模型由渲染线程继续。精灵投影时可预解码小帧，临时像素最多 8 MiB。[并行模型试跑](../../build_qa/motion4-1220/workerFleet16/frames.csv)为 66.94 FPS。[提前投影试跑](../../build_qa/motion4-1220/earlyFleet16/frames.csv)为 67.18 FPS，P95 没有改善，未保留这套额外合并逻辑。保留朝向判断，避免视锥裁掉一部分模型后把下一行误当作同一行。[模型查找](../../apps/desktop/map_models.h)按场景顺序存储，常规编号直接索引，极大和负值另查哈希表，避免按编号分配过量内存。[定向试跑](../../build_qa/motion4-1220/denseFleet16/frames.csv)为 70.62 FPS。各试跑只用于定位。
- 主测中多车高档总绘制次数中位数由 17,598.5 降至 486.5。每帧三角形中位数仍为 21,773,226，模型相关上传仍为 5,270,226 字节。单独打开 GAMS_PRESENT_TRACE 和 GAMS_LOAD_TRACE 的[旧版](../../build_qa/motion4-1220/traceOldFleet16.log)与[新版](../../build_qa/motion4-1220/traceNewFleet16.log)诊断轮，绘制命令记录时间中位数从 5.57 降至 1.10 ms，提交与回读阶段从 12.92 降至 7.88 ms。并行部分有重叠，不能把分段耗时相加当作收益。见[诊断摘要](../../build_qa/motion4-1220/profile.log)。

## 测试条件与复现

2026-12-20。基线是 8d95164a8c7c8f0520dab058332994400e5768eb 加本轮开始时的工作区改动。[初始状态](../../build_qa/motion4-1220/initial.txt)包含 78 个修改和 47 个未跟踪文件，没有暂存。保留[差异统计](../../build_qa/motion4-1220/diff.txt)、[修改前源码](../../build_qa/motion4-1220/original)和[原程序哈希](../../build_qa/motion4-1220/baseHash.txt)。本轮用[上次测试程序](../../build_qa/motion3-1220/gams_ui_tests.exe)重新测量基线。按[场景清单](../../build_qa/motion4-1220/scene.csv)核对新生成的 83 个文件，与[上轮](motion-indexed.md)一致。

Windows x64，Ryzen 5 5600X，RTX 5070，Vulkan 1920 × 1080，MSVC 2022、Qt 6.8.1、CMake Ninja Release。原综合图有 38,818 个固体，多车图有 38,968 个。后者含 16 列三节火车、16 部电梯、16 对重合闪烁板、16 块动画箭头牌和动态水池。模型不限视距，地图视距 32,768，保留过滤、工具透明、大缓存、纹理批处理、动态模型和精灵，关闭整图静态缓存。

每次独立进程预热后走 180 步。t 为步号乘 2°，眼位 (−16 + 40 sin t, 32 sin 2t, 64 + 8 sin t)，偏航 12 sin t 度，俯仰 4 sin 2t 度。模拟时间每步推进 1/30 秒。两版各跑两次，第二次反向排列测试顺序，镜头路线不变。每帧计时含动态更新、绘制和同步回读 8,294,400 字节，排除保存截图和摘要计算。平均 FPS 用 360 除以累计秒数，P95 取第 342 个升序样本，超过 1/60 秒即算慢帧。未测真实地图、游戏、显示器输出、首帧和长期稳定性。

[构建脚本](../../build_qa/motion4-1220/build.cmd)使用独立 build_qa 目录。保留[首次构建](../../build_qa/motion4-1220/build.log)、[依赖重编清单](../../build_qa/motion4-1220/rebuilt.txt)、[渲染器构建](../../build_qa/motion4-1220/rendererBuild.log)、[最终测试构建](../../build_qa/motion4-1220/finalbuild.log)。Qt 部署工具提示缺少 .deps/translations/catalogs.json，未验证 Qt 自带翻译。只构建测试版，未打包。保留[测试版主程序](../../build_qa/motion4-1220/gams.exe)。

[运行脚本](../../build_qa/motion4-1220/bench.py)和[计时核对](../../build_qa/motion4-1220/compare.py)记录了原始命令与断言。以下从项目根目录在新路径复测。复测旧版时改用上轮测试程序和另一个新输出目录。

```powershell
$qa = "$PWD/build_qa/motion4-repeat"
$exe = "$PWD/build_qa/motion4-1220/gams_ui_tests.exe"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
python -B tools/performance/animated_world.py "$qa/scene" --fleet
$i = 0
foreach ($map in 'fleet16384','motion16384','fleet8192','motion8192','motion8192','fleet8192','motion16384','fleet16384') {
    $env:GAMS_ANIMATED_WORLD = "$qa/scene/$map.map"
    $env:GAMS_ANIMATED_OUTPUT = "$qa/run$i"
    $i++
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


## 回归验证

[四项新增测试](../../build_qa/motion4-1220/finalgreen.log)覆盖模型皮肤交错与重合点选、稀疏编号刷新、精灵裁切和混合、图集满页后替换。满页测试最初把所有图片画在同一深度的同一位置，严格深度测试只留下第一张，[原测试误以为应看到最后一张](../../build_qa/motion4-1220/atlasTie.log)。改用平铺后检查了所有 2,048 个位置、跨页复用和释放。测试源码见 [view_performance.cpp](../../tests/integration/view_performance.cpp)。

[165 项相关 GoogleTest](../../build_qa/motion4-1220/regression.xml)通过，覆盖旧 OpenGL 设置仍使用 Vulkan、点选、F5、重合面、透明层、动画和资源释放。有 4 项原本禁用，未跑全部项目测试。独立的 8,192 MDL 和 32,768 SPR 场景，两版各测 384 帧，[旧版](../../build_qa/motion4-1220/oldEndurance.log)与[新版](../../build_qa/motion4-1220/regression.log)的 12 个画面摘要和点选结果一致。32 次点选延迟中位数 2.45 → 1.91 ms，P95 为 3.05 → 2.59 ms，样本有限。见[核对结果](../../build_qa/motion4-1220/verify.log)。另做 [192 帧逐帧像素对照](../../build_qa/motion4-1220/exact.log)，与关闭合批的 Vulkan 路径一致。

## 清理和复核

按[本轮文件清单](../../build_qa/motion4-1220/manifest.csv)核对路径，清除 83 个生成输入、185 张重复截图、547 个编译中间件和临时文件，共 815 项，删除前文件大小合计 1,552,693,549 字节（1,480.76 MiB）。[删除记录](../../build_qa/motion4-1220/cleanup-final.csv)逐项检查无残留。保留[截图对应表](../../build_qa/motion4-1220/captures.csv)、原始逐帧数据、日志、[测试程序哈希](../../build_qa/motion4-1220/finalHash.txt)以及程序依赖。清理后重新执行 compare.py、verify.py 和 heavy.py，读取保留的相同截图并核对哈希，[复核结果](../../build_qa/motion4-1220/recheck.log)一致。
