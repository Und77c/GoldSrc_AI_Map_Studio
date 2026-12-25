# 空心房间的墙体检查 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-hollow-geometry-1221) · [山体通过](../../build_qa/hollow-geometry-1221/dialog.png) · [重复面被拦截](../../build_qa/hollow-geometry-1221/invalid.png) · [空间不足](../../build_qa/hollow-geometry-1221/fit.png) · [整体选中](../../build_qa/hollow-geometry-1221/after.png)

## 结论与实测

基线为 56a1d5b 与[已有的 83 个修改和 68 个未跟踪项](../../build_qa/hollow-geometry-1221/baseline.txt)。Windows x64，MSVC 2022、C++20、Qt 6 Widgets、GoogleTest 1.15.2、Release。仅使用合成数据和仓库固定样例。

[原版复现](../../build_qa/hollow-geometry-1221/before.log)中，给 256 × 256 × 160 的方块复制一个面，墙厚 16，两个方向都错误放行。修改后在预览提示重复面或无法闭合，禁止生成并隐藏「仅制作空壳」。强行勾选隐藏控件并接受对话框，原草稿字节保持不变。

| 专项 | 实测结果 |
| --- | --- |
| [墙体及交互](../../build_qa/hollow-geometry-1221/seams.log) | 15/15 通过。包含完整接触、缺顶、缺顶同时重复地板、墙越界、内腔穿到外面、重复面、整片地形漏列边界和重复地形块 |
| 山体、岩壁和手绘山脊 | 64 块山体和岩壁在两种网格设置下均生成 175 块墙体。96 块远离原点的地形、弯曲山脊通过。32 段岩石向外加壳，53 块墙全部选中并移动 |
| [基础体积、开放笔刷、平面冲突](../../build_qa/hollow-geometry-1221/measure.log) | 3/3 通过 |
| [旧 OpenGL 配置与低顶练习](../../build_qa/hollow-geometry-1221/preview.log) | 2/2 通过。旧设置下 MAP、漫游和 BSP 仍使用 Vulkan。[测试目录检查](../../build_qa/hollow-geometry-1221/modules.log)未找到文件名包含 OpenGL 的模块 |
| [200% 缩放](../../build_qa/hollow-geometry-1221/scale.log) | 3 项重复两轮，6/6 通过。已查看[形状错误](../../build_qa/hollow-geometry-1221/invalid2.png)和[空间不足](../../build_qa/hollow-geometry-1221/fit2.png)截图。英文、日文、韩文、俄文 JSON 解析成功，每种语言均含新增 6 个提示 |

[检查首次接入](../../build_qa/hollow-geometry-1221/partition.log)时，手绘弯曲山脊的切面两侧出现重叠提示。原来分别计算切面的正反方向坐标会产生取整差异。改用相同三个点、反向排列后通过，未放宽容差。期间新增对话框用例直接调用私有接口导致[编译失败](../../build_qa/hollow-geometry-1221/caps-build.log)，改为从临时目录打开合成 MAP 后[复测通过](../../build_qa/hollow-geometry-1221/capsFix.log)。

## 判断范围

[切割与提交](../../apps/desktop/brush_reshape.cpp)使用实际预览写出的 MAP 坐标。[几何检查](../../core/map_core/brush_mesh.cpp)逐块重建双精度凸体，拒绝无效面、重复面和越界。每块先切出的墙须有一个面将其与后续各块以及内腔分开。共面贴合允许，内腔接触外露面会被拦截。确认各块互不穿入后，检查墙体加内腔能否填满外轮廓。整片地形只允许顶点匹配、朝向相反的完整内部接缝连通，低矮山脚可以保留实心。

平面距离容差为 0.000001 地图单位，体积容差取 0.0000001 立方单位与外体积乘 10⁻¹⁰ 中的较大值。仅适用于当前连续切割流程。检查范围为当前固体或本次整片地形。空间不足仍可手动选择仅制作空壳，几何失败无法绕过。

未验证真实地图、其他物体的干涉、全图漏光或漏水、编译后 BSP 的密封性、所有房间之间的可达性和游戏内效果。未做性能估算、全量回归、正式打包或发布。

## 复现

[合成测试源码](../../tests/integration/brush_reshape.cpp) · [配置](../../build_qa/hollow-geometry-1221/config.log) · [初始构建](../../build_qa/hollow-geometry-1221/build.log) · [最终桌面构建](../../build_qa/hollow-geometry-1221/seams-build.log) · [几何测试构建](../../build_qa/hollow-geometry-1221/measure-build.log)

在项目根目录使用独立的空 QA 目录和已有本地依赖。复测时可换一个新目录保存结果。

```powershell
$b='build_qa/hollow-geometry-1221'
New-Item -ItemType Directory -Force "$b/tmp"
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
cmake --build $b -j 7 --target gams_tests
$env:GAMS_HOLLOW_SHOT="$pwd/$b/dialog.png"
$env:GAMS_HOLLOW_SELECTION_SHOT="$pwd/$b/after.png"
$env:GAMS_ROOM_FIT_SHOT="$pwd/$b/fit.png"
$env:GAMS_ROOM_INVALID_SHOT="$pwd/$b/invalid.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.Hollow*'
& "$b/gams_tests.exe" '--gtest_filter=MapDiagnostics.SmallBrushUsesClippedVolumeAndStrictThreshold:MapDiagnostics.OpenBrushRequiresAnEscapingDirectionAndAnInterior:MapDiagnostics.PlaneConflictsUseGeometryOrientationAndBrushScope'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:FirstMapExercise.LowCeilingAccountsForPlayerOffset'
$env:QT_SCALE_FACTOR='2'
$env:GAMS_ROOM_INVALID_SHOT="$pwd/$b/invalid2.png"
$env:GAMS_ROOM_FIT_SHOT="$pwd/$b/fit2.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.HollowRoomChecks*' --gtest_repeat=2
```

## 清理

按[本轮清单](../../build_qa/hollow-geometry-1221/rebuildable.csv)核对每个文件的位置、链接属性、大小和修改时间。保留测试版、运行依赖、截图、日志和合成用例。

删除 487 个可重建的编译中间文件、测试程序和缓存。按文件长度实测合计 635,791,909 字节（606.34 MiB），清单残留 0 项。测试版清理前后 SHA-256 均为 F626BA5E944BB7A30B57F07FE2D48FC9399E88086291680216FDAB5F1DAC6F3F。[最终状态](../../build_qa/hollow-geometry-1221/final-status.txt)相对基线新增两个核心几何文件的修改及本报告，其余编辑在已有修改的文件内。无暂存改动，`git diff --check` 通过。
