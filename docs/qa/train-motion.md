# Vulkan 火车、电梯和重合纹理移动压测

2026-12-20。基线为 8d95164a8c7c8f0520dab058332994400e5768eb 加工作区的已有改动，已含[上一轮 MDL 优化](mdl-motion.md)。[初始状态](../../build_qa/train-1220/initial.txt)有 77 个已修改、45 个未跟踪文件，无暂存。[差异统计](../../build_qa/train-1220/diff.txt)及[渲染源码原件](../../build_qa/train-1220/original)保留在独立 QA 目录。只构建 [x64 测试版（已清理）](refine-1224.md#archive-train-1220)。

## 同路线实测

| 场景 | 动态 MDL 和 SPR 各有 | 优化前 FPS | 优化后 FPS | 提升 | 帧耗时中位数 ms 前 → 后 | P95 ms 前 → 后 |
|---|---:|---:|---:|---:|---:|---:|
| 多车 | 8,192 | 16.77 | 55.63 | 231.7% | 59.55 → 17.67 | 62.30 → 21.11 |
| 多车 | 16,384 | 14.72 | 38.30 | 160.3% | 67.69 → 25.95 | 71.90 → 30.67 |
| 原图 | 8,192 | 16.70 | 57.97 | 247.2% | 59.53 → 17.04 | 63.69 → 19.72 |
| 原图 | 16,384 | 14.61 | 38.80 | 165.6% | 68.17 → 25.42 | 72.73 → 30.56 |

[分轮结果](../../build_qa/train-1220/runs.csv)、[合并结果](../../build_qa/train-1220/totals.csv)、[逐帧原始数据所在目录](../../build_qa/train-1220)和[截图摘要](../../build_qa/train-1220/images.csv)。每个 tag 对应同名目录中的 frames.csv 和 result.xml。多车低档有效旧版为 baseFleet8a、baseFleet8b。多车高档示例见[旧版](../../build_qa/train-1220/baseFleet16/frames.csv)与[新版](../../build_qa/train-1220/optFleet16/frames.csv)。四组共 2,880 帧，逐步核对相同位置的像素摘要、可见模型数、三角形数、模型上传量与颜色回读大小，新旧一致。每次另校验起点和第 0、45、90、135 步的 PNG。原图两档各四个不同视点与上一轮截图一致。多车图可查看[起点](../../build_qa/train-1220/optFleet16/start.png)、[升降台移动](../../build_qa/train-1220/optFleet16/step45.png)、[列车到另一端](../../build_qa/train-1220/optFleet16/step90.png)和[返程](../../build_qa/train-1220/optFleet16/step135.png)。

多车高档每帧地图几何上传中位数从 12,328,830 降至 1,038,264 字节，减少 91.6%。绘制调用中位数从 34,730 降至 17,598.5。单帧超过 33.33 ms 的次数从 360/360 降至 2/360。仍有 360/360 帧超过 16.67 ms。多车低档超过 33.33 ms 的次数从 360 降到 1，超过 16.67 ms 的还有 277 帧。

按 [HINT 与 VIS 排查说明](hint-vis.md)记录[慢帧位置](../../build_qa/train-1220/slow.csv)。新版多车高档两次最长均在第 74 步，眼位 (5.20, −28.76, 68.24)，偏航 6.36°，俯仰 −3.60°。相同步旧版 76.34、75.72 ms，新版 36.07、36.24 ms，均看到 16,217 个 MDL、提交 22,899,560 个三角形。测试输入是未编译的 MAP，无 BSP 叶区或 PVS 可查，未做 HINT 切分。没有单独测定剩余时间中各效果的占比。

## 做了哪些改动

- [小样](../../tests/integration/view_performance.cpp)中仅移动一辆车并转头，旧版仍上传 432,360 字节、绘制 1,201 次。[优化前断言失败](../../build_qa/train-1220/red.log)，[优化后通过](../../build_qa/train-1220/final.log)。[WalkGpu](../../apps/desktop/walk_gpu.cpp) 为大型流式纹理场景缓存固定地形，按原顺序提交可见索引，一组最多八种纹理。动态实体、透明工具、动画材质和跨裁切面几何仍按原路径处理。新增 [Vulkan 地形缓冲](../../apps/desktop/brush_vulkan.cpp)和[顶点变换](../../apps/desktop/brush_vulkan.vert)，保持与 CPU 相同的先减眼位再投影顺序。x64 地形顶点上限为 64 MiB。
- 仅做第一项时，[多车高档试跑](../../build_qa/train-1220/trialFleet16/frames.csv)为 19.15 FPS。随后发现移动一辆车会重算远处完全无关的重合面。[复现](../../build_qa/train-1220/cutRed.log)后修改 [CoplanarFaces](../../apps/desktop/coplanar_faces.h)，复用空间树，重查原位置和新位置附近的裁切，同时保留相邻共享面之间的依赖。列表尺寸变化、超过 512 处改变或材质及可见性设置改变时完整重算。[12 项定向测试通过](../../build_qa/train-1220/cut.log)。中间版数据不计入主表。
- 首次增量编译后小样退出时[发生访问异常](../../build_qa/train-1220/opt.log)，构建记录显示共享数据结构变化后有使用方没有重编。重新编译所有涉及该结构的目标后[通过](../../build_qa/train-1220/fresh.log)，后续改动也重编对应的头文件使用方，未复现。首次编译重合面小样时的坐标类型收窄已修正。保留[初次构建](../../build_qa/train-1220/build.log)、[基线构建](../../build_qa/train-1220/basebuild.log)、[依赖重编](../../build_qa/train-1220/freshbuild.log)、[重合面重编](../../build_qa/train-1220/cutBuild.log)及[最终构建](../../build_qa/train-1220/finalbuild.log)日志。

## 地图来源与测量条件

根据[制图专题](../../resources/tutorials/catalog.json)和[原文索引](../../resources/tutorials/reading.json)查阅本机缓存并核对 SHA-256。The303 [循环纹理](https://www.the303.org/tutorials/gold_texture_p4.htm) 与[水面](https://www.the303.org/tutorials/gold_texture_p6.htm)介绍 +0 到 +9 连续命名及水实体。TWHL [Water](https://twhl.info/wiki/page/Tutorial:_Water)、[电梯](https://twhl.info/wiki/page/Tutorial:_Elevators_using_func_train)、[列车](https://twhl.info/wiki/page/Vlatitude:_Func_train_Tutorial)说明水纹、路径点及按包围盒中心定位。五篇正文哈希前缀依次为 12e25ea8e04b、e438f1248c0e、4dfae7379223、736540a62972、c1a334d8d5e0。

实测[输入清单](../../build_qa/train-1220/scene.csv)有 83 个文件。其中 81 个与上轮逐字节摘要一致。原图 38,818 个固体，含一列三节车、一部电梯、一对完全重合的前后板、一块循环箭头牌和水池。多车图 38,968 个固体，共 16 列三节车、16 部电梯、16 对重合面板、16 块箭头牌及原水池。每组新增列车和电梯有独立的 path_corner 往返路径，运动相位依次错开 24°。使用 renderfx 9 至 11 控制前层闪烁露出背板。十帧水纹和箭头以模拟时间 10 Hz 循环。[初版小平台](../../build_qa/train-1220/baseFleet8/start.png)在端点被紫色路径标记遮住，[升降画面测试失败](../../build_qa/train-1220/baseFleet8.log)。平台加宽并重新对齐路径点后，两版均使用修正图。初版数据不计入主表。标记仍会局部挡住车厢或平台。按固定视角分别验证各组移动、换帧和闪烁，并检查还原后的整图。

Windows x64，Ryzen 5 5600X，RTX 5070，MSVC 2022，Qt 6.8.1，CMake Ninja Release。实测 Vulkan 1920×1080，纹理模式、过滤、大缓存、纹理批处理和工具透明开启，整图静态缓存关闭。模型不限视距，地图视距 32,768。每版每图两次独立进程，正反顺序。每次预热及分项检查后 180 步，角度 t = 2° × 步号，眼位 (−16 + 40 sin t, 32 sin 2t, 64 + 8 sin t)，偏航 12 sin t 度，俯仰 4 sin 2t 度。动画每步前进 1/30 秒，计时包含更新、渲染和同步回读 8,294,400 字节，摘要和保存截图在计时之外。FPS 用 360 除以累计秒数，P95 取第 342 个升序样本，增幅按未舍入时间计算。未计首次建缓存时间。

仅测合成图的同步渲染速度。火车、电梯、水纹由测试推进，未验证游戏模拟、搭乘碰撞、真实地图、屏幕最终显示或长时间内存增长。地形缓存需显存充足，光照、动态天空、网格、选中固体及编辑预览等路径的性能收益未验证。未启动游戏、编译 BSP 或打包。Qt 部署提示缺少 .deps/translations/catalogs.json，未部署 Qt 自带翻译。

## 回归与复测

[150 项 GoogleTest](../../build_qa/train-1220/regression.xml)通过，含旧 OpenGL 设置下仍选 Vulkan、F5、重合面、工具透明、选择、点选和新增缓存用例。原有四项禁用未运行，未跑全套。另在 8,192 MDL 和 32,768 SPR 的独立耐久样例上各跑 384 帧，[旧版](../../build_qa/train-1220/oldEndurance.log)与[新版](../../build_qa/train-1220/regression.log)的 12 个画面摘要及 32 次点选结果相同。点选中位数和 P95 从 2.37 / 2.84 到 2.33 / 2.74 ms，差异小，不能断言点选提速。见[复核记录](../../build_qa/train-1220/verify.log)。

复测需保留合成底图和动画资产。使用[本轮构建参数](../../build_qa/train-1220/build.cmd)在新建的独立 build_qa 目录编译，主目标 gams 和 gams_ui_tests。若重建旧版，使用相同测试、生成器及构建选项，将 original 里的六个桌面源码与头文件以及 brush_vulkan.vert 作为旧渲染输入，单独构建，勿替换当前工作区。渲染对照入口和时间区间一致。改过共享头文件时应从新目录构建以避免旧对象。以下命令复测新版。

```powershell
$work = "$PWD/build_qa/train-repeat"
$exe = "$PWD/build_qa/train-1220/gams_ui_tests.exe"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:PATH = "$PWD/.deps/bin;$env:PATH"
python -B tools/performance/animated_world.py "$work/scene" --fleet
$names = 'fleet16384','motion16384','fleet8192','motion8192','motion8192','fleet8192','motion16384','fleet16384'
$i = 0
foreach ($name in $names) {
    $env:GAMS_ANIMATED_WORLD = "$work/scene/$name.map"
    $env:GAMS_ANIMATED_OUTPUT = "$work/run$($i++)"
    New-Item -ItemType Directory $env:GAMS_ANIMATED_OUTPUT -ErrorAction Stop
    & $exe '--gtest_filter=ViewPerformance.VulkanAnimatedWorldRoute'
    if ($LASTEXITCODE) { throw "Failed $name" }
}
$env:GAMS_ENDURANCE_CYCLES = '2'
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_TURBINE = "$PWD/build_qa/round12/turbine"
$env:GAMS_BOUNDARY_QA = '1'
& $exe '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:ViewPerformance.*Vulkan*:ViewPerformance.*Marker*:ViewPerformance.PointSampling*:VulkanCoplanar.*:VulkanMixedOverlap.*:VulkanToolTransparency.*:VulkanFaceSelection.*:PointPicking.*:WalkEntities.*:SoftwareOverlay.*-ViewPerformance.VulkanAnimatedWorldRoute'
```

[进程驱动](../../build_qa/train-1220/bench.py)、[对比脚本](../../build_qa/train-1220/compare.py)与[慢帧和点选复核](../../build_qa/train-1220/verify.py)供查阅本轮运行方法，原始脚本按保留目录的命名读取，截图核对在清理前执行。旧版原图低档第一轮使用 maps 目录，其余正式轮用 scene，已核对相同文件的哈希。

## 清理核验

对照[生成清单](../../build_qa/train-1220/manifest.csv)与[删除记录](../../build_qa/train-1220/cleanup.csv)，移除 804 个临时文件，按文件大小合计释放 1,501,121,090 字节（1,431.58 MiB），复核无残留。哈希检查发现多车场景预热起点与[第 0 步](../../build_qa/train-1220/optFleet16/step0.png)存在相位差，两个画面均保留。保留测试版、运行依赖、日志、逐帧数据、代表截图及初版小平台被遮挡的证据。
