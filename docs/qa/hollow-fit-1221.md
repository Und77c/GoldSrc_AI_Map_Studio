# 空心房间的站立空间检查 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-hollow-fit-1221) · [空间不足](../../build_qa/hollow-fit-1221/fit.png) · [200% 缩放](../../build_qa/hollow-fit-1221/fit2.png) · [整片山体](../../build_qa/hollow-fit-1221/dialog.png) · [测试源码](../../tests/integration/brush_reshape.cpp)

## 实测

基线为 56a1d5b 和[已有工作区改动](../../build_qa/hollow-fit-1221/baseline.txt)。Windows x64、MSVC 2022、Qt 6、GoogleTest 1.15.2、Release，仅合成数据。

[修复前](../../build_qa/hollow-fit-1221/before.log)，64 × 64 × 104 的方块向内掏空 17 单位，剩下 30 × 30 × 70，仍可直接生成墙体。现在 MapEditor::hollowBrush 根据生成方向和设定值判断能否容纳一个 32 × 32 × 72 的站立玩家。单个凸固体用各面的内向法线和碰撞盒半尺寸求可用位置。整片地形按共用地板高度检查，排除与本次生成的墙体及碰撞斜面相交的区域。

| 场景 | 结果 |
| --- | --- |
| 64 × 64 × 104，向内 16 | 正好容纳，允许生成 |
| 同一方块向内 17 | 默认禁用，建议墙厚减至 16 或向外加壳。手动选择「仅制作空壳」可生成 6 块墙，撤销恢复原图 |
| 同一方块向外 17，再切回向内 | 向外允许，切回后重新禁用。取消不改草稿 |
| 同一方块向内 32 | 已无内腔，不提供强制生成选项 |
| 64 × 64 × 103 和 63 × 64 × 104 | 墙厚 16 时分别差 1 单位高、宽，均不满足。改为 15 均满足 |
| 96 × 96 × 96 与 256 × 96 × 128 的楔形 | 前者受斜面挤压无法容纳，后者靠高端有足够空间 |
| 48 × 48 × 80 和 430 × 414 × 160 的合成岩石 | 原空间分别不满足、满足。大岩石向外加壳后仍能整体移动 |
| 16 段山体，长 384，厚 16 | 宽高 256 × 96、56 × 192 均不满足。256 × 192 可跨 24 单位宽的分块站立 |

[11 项掏空专项](../../build_qa/hollow-fit-1221/final.log)通过，[200% 缩放重测新增 3 项两轮](../../build_qa/hollow-fit-1221/repeat.log)通过。[低顶跟练与旧 OpenGL 配置专项](../../build_qa/hollow-fit-1221/preview.log)通过，RTX 5070 上 3D、F5 和返回 3D 均为 Vulkan。[测试目录未发现 OpenGL 文件](../../build_qa/hollow-fit-1221/modules.log)。英语、日语、韩语和俄语的新增翻译键及占位符已核对。

## 范围与限制

判断的是本次壳体里是否有空间放下碰撞盒。刚好相切视为可容纳，几何容差为 0.0001 单位。建议的单块墙厚依据空间约束计算，最终仍须通过实际切分和封闭检查。未验证任意地形、入口、连通性、坡面可行走性、实际出生点或其他物体的占用。未使用真实地图、编译 BSP、启动游戏或 HLDS，未评估性能收益，未跑全量回归或打包发布。

## 复测命令

在项目根目录使用新的 QA 目录。[配置](../../build_qa/hollow-fit-1221/config.log) · [初次构建](../../build_qa/hollow-fit-1221/build.log) · [最终构建](../../build_qa/hollow-fit-1221/final-build.log)

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$b='build_qa/hollow-fit-repeat'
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
$env:GAMS_HOLLOW_SHOT="$pwd/$b/dialog.png"
$env:GAMS_ROOM_FIT_SHOT="$pwd/$b/fit.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.Hollow*'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:FirstMapExercise.LowCeilingAccountsForPlayerOffset'
$env:QT_SCALE_FACTOR='2'
$env:GAMS_ROOM_FIT_SHOT="$pwd/$b/fit2.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.HollowRoomChecks*:BrushReshape.HollowStandingHull*' --gtest_repeat=2
```

## 清理

按[本轮清单](../../build_qa/hollow-fit-1221/rebuildable.csv)核对 QA 目录、路径、链接属性、大小和修改时间。保留测试版、运行依赖、复现用例、截图和日志。

删除 456 个编译中间文件、测试程序及缓存，按删除前长度合计 593,577,467 字节（566.08 MiB），清单残留 0。测试版清理前后 SHA-256 均为 411CE691A5878E92000BB30B16FEF0036C174EED8A6B8E6357A120C2CCE8B39A。[最终状态](../../build_qa/hollow-fit-1221/final-status.txt)较基线新增本报告，未暂存，git diff --check 通过。
