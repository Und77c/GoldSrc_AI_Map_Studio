# 第 32 轮 · Vulkan F5 光照采样

2026-12-19。基线为 `8d95164a8c7c8f0520dab058332994400e5768eb` 加本地改动，包含第 31 轮顶点上传优化。开始时没有暂存差异，已有 52 个修改文件和 21 个未跟踪文件。保留[初始清单](../../build_qa/round32/initial.txt)及[差异统计](../../build_qa/round32/diff.txt)。旧版使用上轮同一工作区生成的 `build_qa/round31/gams_ui_tests.exe`，本轮重新采集数据。新版在独立的 `build_qa/round32` 构建。

## 问题和改动

实测百万面合成图正对阵列时，首转采样 223.17 毫秒，随后原地截图重绘 56.61 毫秒，第二遍转回该位置又需 150.68 毫秒。`WalkLighting::sampleSurfaces` 之前把经阴影测试确认没有任何光照贡献的面也写入 32 MiB 完整光照缓存。即使底层环境光数组共享，缓存仍按每个面的完整尺寸计算成本。

先加两项 GoogleTest 用旧采样逻辑复现。[旧版结果](../../build_qa/round32/red.log)显示 1,280 张 48×48 的全遮挡采样网格会挤掉前方亮面的缓存，单个全遮挡面也占用完整缓存。两项在[修复后](../../build_qa/round32/focused.log)均通过。逐个与全量采样对照，确认初始关灯、开灯、同一编号在遮挡区和亮区来回切换时颜色和采样原点一致。

本轮修改 `apps/desktop/walk_lighting.cpp` 和同名头文件。

- F5 并行绘制时，只有确认不受光的静态面才使用标记。判据是已有光照贡献上界低于阈值，或完整采样没有产生任何光源贡献。判断在应用开关和闪烁强度之前进行。关灯时仍保留可被该灯照到的面及其光照层。
- 以笔刷编号选择槽位。复用前核对 Qt 共享面列表、面序号和采样轴，冲突时替换旧标记。命中时按原尺寸和坐标返回共享环境光数组，跳过重复阴影射线。`prepareAhead` 也会略过这些面。灯光对象随漫游场景重建，改变反射次数也会清空标记。
- 首次收到贡献时再创建相应的光照层。常亮通道直接写入第 0 层，其余通道按需建立索引。动态笔刷、自发光和反射面板不使用新增的暗面标记。
- **估算** 按 64 位 Qt 的 24 字节共享列表和三个 128 位集合计算，最多 65,536 个槽，约 4.5 MiB。32 位上限为 8,192 个槽。此数不含分配开销和被共享引用保留的几何数据。未实测进程峰值变化。

## 实测条件

Windows x64，MSVC 2022，Qt 6.8.1 Widgets，CMake Ninja Release，GoogleTest 1.15.2。实窗日志确认 3D 和 F5 均使用 Vulkan、RTX 5070、1004×647。三张合成 MAP 及 lagoon.wad 均核对[原文件大小和 SHA-256](../../benchmarks/round29/inputs.csv)。同一眼位 (0, 0, 65)，从 +X 转向 +Y，在 35° 至 145° 之间转头两遍。MAP 和模型视距均为 0。关闭直接呈现、限帧、模型与纹理动画。未调整光源、阴影精度和采样间距。

表中成对数据为中位数 / P95，单位毫秒。P95 取升序第 ⌈0.95 × n⌉ 项，短组 P95 即最大值。

### 光照采样

单独开启追踪，每图每版各 1 个进程，两遍各 8 帧，取每步标记后的第一帧，排除额外截图绘制。`sample_us` 是 `rasterizeMap` 内所有 `sampleSurfaces` 调用的墙钟时间，不包括几何提交、预取或 GPU 回读。见[逐帧追踪](../../benchmarks/round32/trace.csv)。

| 合成图 | 首转旧 → 新 | 第一遍旧 → 新 | 第二遍旧 → 新 |
| --- | ---: | --- | --- |
| 1,048,576 面柱体 | 223.17 → 197.29 | 97.91 / 223.17 → 50.88 / 197.29 | 98.17 / 151.11 → 29.99 / 36.14 |
| 8,323,572 面柱体 | 303.00 → 227.59 | 301.35 / 326.41 → 109.09 / 227.59 | 294.59 / 322.50 → 45.94 / 61.57 |

32 个对应帧的并行组数、批数、提交面数和几何上传字节数一致。第二遍 8 帧的纹理上传总量在百万面图从 14,179,680 降到 1,592,640 字节，最大图从 5,876,320 降到 0。最大图第二遍场景遍历中位耗时 160.97 毫秒，已高于光照采样。

### 整帧重绘、线框与点选

关闭追踪。整帧计时从设置视角到同步回读结束，点选计到鼠标事件返回。百万面图用两个独立进程的原始样本合并统计，六面体和最大图各一个进程。数据见[逐步计时与截图哈希](../../benchmarks/round32/timings.csv)。

| 场景面数 | 每版每遍样本数 | F5 第一遍旧 → 新 | F5 第二遍旧 → 新 |
| ---: | ---: | --- | --- |
| 393,216 | 24 | 22.19 / 33.15 → 20.18 / 32.63 | 20.24 / 24.41 → 18.24 / 23.68 |
| 1,048,576 | 48 | 186.61 / 258.47 → 111.47 / 257.78 | 179.93 / 248.60 → 114.73 / 133.74 |
| 8,323,572 | 8 | 541.87 / 848.91 → 361.06 / 735.80 | 572.01 / 607.27 → 289.54 / 376.99 |

| 场景面数 | 每版线框 / 点选样本数 | 线框旧 → 新 | 点选旧 → 新 |
| ---: | ---: | --- | --- |
| 393,216 | 24 / 12 | 1.45 / 2.36 → 1.38 / 1.79 | 3.01 / 14.75 → 2.99 / 14.95 |
| 1,048,576 | 48 / 24 | 1.73 / 2.26 → 1.79 / 2.47 | 1.59 / 4.64 → 1.66 / 5.25 |
| 8,323,572 | 3 / 3 | 7.36 / 9.57 → 6.39 / 9.84 | 6.86 / 16.65 → 6.17 / 16.44 |

含追踪组共 12 对首视点截图哈希一致。各组均通过 56,000 单位外标记物的可见性检查。百万面图线框和点选略慢，发生在进入 F5 前，未验证原因。百万面图首次转头整帧两次分别为 470.68 → 478.04、461.74 → 440.95 毫秒，未证实稳定改善。最大图重复转头仍有明显卡顿。

按 [HINT 与 VIS 排查方法](../qa/hint-vis.md)核对慢帧。合成源 MAP 没有 BSP 叶区及 PVS，无法判断是否存在可优化的潜在可见集。未改变场景遮挡。未测真实地图、其他显卡、x86、显示器实际呈现帧间隔或游戏内帧率。只构建 QA 测试版。

## 复测命令

[199 项 GoogleTest](../../build_qa/round32/regression.xml)全部通过，覆盖灯光切换与闪烁、软件阴影、发光贴图、光追预览、F5、MAP、BSP、点选、纹理和 384 帧动画。原有禁用计时项未运行。[实窗日志](../../build_qa/round32/regression.log)确认保留旧 OpenGL 设置时 MAP 和 F5 仍使用 Vulkan。QA 构建目录未发现 OpenGL 模块，未检查发布包。

在项目根目录用 MSVC 2022 x64 开发环境，创建独立 QA 目录并使用本机依赖。见[首次构建](../../build_qa/round32/build.log)和[增量构建](../../build_qa/round32/updated-build.log)日志。Qt 部署工具提示缺少 `.deps/translations/catalogs.json`，未部署 Qt 翻译。

```powershell
$qa = "$PWD/build_qa/round32"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:TMP = $env:TEMP = "$qa/tmp"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 8
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:GAMS_BOUNDARY_QA = '1'
$env:GAMS_TURBINE = "$PWD/build_qa/round12/turbine"
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_CYCLES = '2'
& "$qa/gams_ui_tests.exe" '--gtest_filter=Vulkan*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:SoftwareOverlay.*:PointPicking.*:WalkEntities.*:TextureLights.*:Hardware/BrushRendererTest.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.Vulkan*:EditorLayoutTest.PerformancePanelDistanceAndViewportLifecycle:ViewPerformance.*Vulkan*:EditorLayoutTest.*RayPreview*'
python -B benchmarks/round32/check.py
```

压测使用 `ViewPerformance.UnlimitedFaces`，按[第 30 轮步骤](../../benchmarks/round30/README.md)逐进程指定新的 CSV 文件。prism1、prism2 为百万面常规组，box 为六面体常规组，large 为最大图短组。trace、heavy 分别为百万面与最大图的追踪短组。仅短组设 `GAMS_STRESS_SHORT=1`，仅追踪组打开两个 TRACE 开关。本机保留[实测脚本](../../build_qa/round32/compare.ps1)和原始日志。仓库内复核脚本只读取已保存的 CSV。

## 清理与复核

保留[本轮测试版](../../build_qa/round32/gams.exe)、测试程序、运行库、原始日志和测量数据。按[清单](../../build_qa/round32/cleanup.csv)核对路径和重解析点，删除编译中间文件、重复输出和临时缓存共 400 个，文件长度合计 522,166,073 字节，逐项确认已删除。系统拒绝删除 `build_qa/round32/tmp/VBCSCompiler` 中的 14 个编译服务缓存文件，暂留 2.30 MiB。补入同版 Qt6Test.dll 后，清理完毕再次独立运行[10 项定向测试](../../build_qa/round32/standalone.log)，全部通过，未重复计入主回归。
