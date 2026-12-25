# 多结构内部纹理替换修复 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-interior-fix-1221) · [摘要](../../build_qa/interior-fix-1221/hash.log) · [最终专项日志](../../build_qa/interior-fix-1221/verified.log) · [重复验证](../../build_qa/interior-fix-1221/repeat.log)

## 结果

基于 56a1d5b 及已有工作区改动。Windows x64，MSVC 2022、C++20、Qt 6.8.1、CMake Ninja Release、GoogleTest。仅合成数据。当前源码中[两项已知问题](interior-multi-1221.md)在修复前都能复现。[修复前 7 项](../../build_qa/interior-fix-1221/before.log)包含两个原样例及五项新增验证，6 项失败，缺块对照通过。

| 场景 | 实测修复前 | 实测修复后 |
|---|---|---|
| 两块相距 0.0005 | 误换 2 面 | 0 面 |
| 两块贴墙砖之间留 0.0005 缝 | 5 面，误换 3 面 | 仅两块砖各自的贴墙面 |
| X 为 16384，间隙 0.0005，显示坐标重合 | 误判贴合 2 面 | 0 面 |
| 65 块拼满一张墙面，顺序或乱序 | 193 面，漏墙面 | 194 面全对 |
| 66 个位置缺 1 块 | 191 面，保留墙面 | 191 面，保留墙面 |

[首轮 29 项通过](../../build_qa/interior-fix-1221/after.log)后补测[两个失败场景](../../build_qa/interior-fix-1221/edge.log)。乱序 2047 条覆盖一面墙时，裁剪碎片过多导致漏判。按空间位置排序后，完整覆盖返回 1 面，拿掉一条返回 0 面。此项只测核心函数。用带山体标记的四个方块模拟两组相距 0.0005 的结构，单击曾扩选到 4 块并换 4 面，修复后只扩选本组 2 块并换 2 面。

最终 31 项全部通过，其中 18 项内部纹理测试、11 项上轮独立样例、2 项涉及共用几何计算的专项。另选 12 项边界用例重复两轮，均通过。双山体换 336 面，172 块带孔结构换 604 面，逐面核对均无错漏。验证了跨实体隔离、特殊纹理保护、预览与撤销。[旧 OpenGL 设置下的 Vulkan 验证](../../build_qa/interior-fix-1221/vulkan.log)单独通过，3D 和 F5 报告 Vulkan（RTX 5070）。[启动检查](../../build_qa/interior-fix-1221/smoke.log)退出码 0。

## 实现与范围

[桌面端](../../apps/desktop/interior_texture.cpp)仅用显示包围盒筛选邻块，位置判断交给[地图核心](../../core/map_core/brush_mesh.cpp)的 fullyCoveredBrushFaces。按 MAP 原始平面，在局部双精度坐标下核对反向共面，逐块扣除覆盖部分。贴合距离容差 1e-8，法向分量容差 1e-10。单击扩选要求双向完整覆盖。单面裁剪按每次切平面前待处理的顶点数累计，超过 200 万或需保留超过 4096 片时保守跳过。一次选择上限仍为 2048 块。

未验证真实地图、游戏内结果、实际地图编译、x86、2048 块完整界面流程以及所有极端几何。未做性能估算或全量回归。测试版未打包发布。

## 复现

[新增测试](../../tests/integration/interior_texture.cpp)随 gams_ui_tests 编译。独立测试目录里的[附加配置](../../build_qa/interior-fix-1221/extra.cmake)只为本轮目标加上[上轮 11 项样例](../../build_qa/interior-multi-1221/multi.cpp)。[配置日志](../../build_qa/interior-fix-1221/config.log) · [构建日志](../../build_qa/interior-fix-1221/build-final.log)。

```powershell
$b="build_qa/interior-fix-1221"
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_SCALE_FACTOR='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON "-DCMAKE_PROJECT_GoldSrcAIMapStudio_INCLUDE=$pwd/$b/extra.cmake"
cmake --build $b -j 8 --target gams_ui_tests gams
& "$b/gams_ui_tests.exe" '--gtest_filter=MultiJoint.*:InteriorTextureTest.*:InteriorSelection.*:BrushCarve.BoundaryCheckDistinguishesEqualVolumeFromEqualShape:CarveReviewTest.CarvedEntitySlabAtVolumeLimitIsLocatedPreviewedCancelledAndUndone' '--gtest_color=no'
& "$b/gams_ui_tests.exe" '--gtest_filter=InteriorTextureTest.ShuffledStrips*:InteriorTextureTest.SlopedWall*:InteriorSelection.ExpansionStops*:InteriorSelection.Narrow*:InteriorSelection.Many*:InteriorSelection.Rounded*:MultiJoint.Tiles*:MultiJoint.*Gap' '--gtest_repeat=2' '--gtest_color=no'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
& "$b/gams.exe" --smoke-test
```

## 清理与复核

确认[生成清单](../../build_qa/interior-fix-1221/generated.csv)内的编译中间文件、测试程序和缓存已清理，共 462 个文件，按长度合计 616,667,496 字节（588.10 MiB）。[清理记录](../../build_qa/interior-fix-1221/cleanup.log)显示剩余 0 项。保留当前测试版及所需依赖，主程序和 MCP 摘要未变。[清理后启动](../../build_qa/interior-fix-1221/after-clean.log)退出码 0，测试目录内未找到名称含 OpenGL 的模块。
