# 掏空后的自动选择 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-hollow-select-1221) · [改动前截图](../../build_qa/hollow-select-1221/before.png) · [改动后截图](../../build_qa/hollow-select-1221/after.png) · [测试源码](../../tests/integration/brush_reshape.cpp)

## 实测

用户录屏约第 5 秒可见 32 分段岩石、向外加壳、厚度 27，预告生成 56 块墙体。第 20 到 27 秒仅底部选中。原程序的 MapEditor::commitShape 对单个固体的改形结果只取第一块。现在 hollowBrush 把本次所有墙块的实体和编号交给 finishShapeCommit，整片地形仍使用原结果选区。成功后从绘制工具切回选择工具，无需永久编组。不改变切分算法。F5 在没有可用出生点时仍可定位原先的第一块地板，改选后清除该定位。

在 56a1d5b 和[已有工作区改动](../../build_qa/hollow-select-1221/baseline.txt)上，使用 VS 2022、Qt 6、CMake、GoogleTest 1.15.2，Windows x64 Release。合成岩石 430 × 414 × 160，种子 37，32 分段，向外加壳 27。另测 256 × 256 × 160 方块向内掏空 16。在目标前后各插入一个无关方块，检查顶视图按一次向右方向键后的边界变化，网格 16。

| 场景 | 修复前移动 | 修复后移动 |
| --- | --- | --- |
| 岩石 | 1 / 53 | 53 / 53 |
| 方块房间 | 1 / 6 | 6 / 6 |
| 两侧无关方块 | 0 / 2 | 0 / 2 |

[首轮复现](../../build_qa/hollow-select-1221/before.log)中，绘制模式下按方向键没有移动。测试保留工具状态断言，增加失败时手动切换到选择工具再测移动，[得到旧实现计数](../../build_qa/hollow-select-1221/before-move.log)。[修复后 8 项通过](../../build_qa/hollow-select-1221/after.log)，检查新选区、未自动编组、F5 进入方块房间、撤销移动和撤销掏空，含原有地形与单体专项。[200% 缩放重复两轮](../../build_qa/hollow-select-1221/repeat.log)均通过。另测[跟练与旧 OpenGL 设置](../../build_qa/hollow-select-1221/preview.log)，2 项通过，3D、F5 和返回均报告 Vulkan，RTX 5070。[OpenGL 文件数为 0](../../build_qa/hollow-select-1221/modules.log)。

合成岩石与录屏的随机外形不同。没有读取或改写真实地图，没有验证录屏原始几何、BSP 编译、游戏内效果和性能收益。未启动游戏或 HLDS，未跑整套回归、打包或发布。

## 复现命令

[配置](../../build_qa/hollow-select-1221/config.log)、[测试构建](../../build_qa/hollow-select-1221/build.log)、[最终构建](../../build_qa/hollow-select-1221/after-build.log)。在项目根目录用新 QA 路径。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$b='build_qa/hollow-select-repeat'
New-Item -ItemType Directory "$b/tmp"
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:VSLANG=1033
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_HOLLOW_SELECTION_SHOT="$pwd/$b/after.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.Hollow*'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:FirstMapExercise.RoomEvidenceSurvivesResumeButNotUnrelatedPaintOrMissingWall'
$env:QT_SCALE_FACTOR='2'
$env:GAMS_HOLLOW_SELECTION_SHOT="$pwd/$b/highdpi.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.HollowSelectsOnlyNewWallsForImmediateMove' --gtest_repeat=2
```

## 清理

按[本轮生成清单](../../build_qa/hollow-select-1221/rebuildable.csv)核对独立 QA 目录内的文件路径、链接、大小和修改时间。保留测试版、依赖、日志、复现用例与截图。

删除 456 个中间文件、测试程序和缓存，按删除前长度实测释放 593,026,329 字节（565.55 MiB），清单残留 0。测试版清理前后 SHA-256 一致，均为 27B442B696AC0B5615C48E1D43247298F73BF47579C7509897F7993FA9B30C16。[最终状态](../../build_qa/hollow-select-1221/final-status.txt)较基线新增本报告，未暂存，git diff --check 通过。
