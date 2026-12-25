# F5 行走触发专项 · 2026-12-21

## 怎样试走

用[本次测试版（已清理）](refine-1224.md#archive-walk-trigger-1221)打开[固定合成工程](../../tests/fixtures/room/walk-trigger.gams)。工程引用[合成地图](../../tests/fixtures/room/walk-trigger.map)、[网格纹理](../../tests/fixtures/room/grid.wad)和[面板与警示纹理](../../tests/fixtures/wad/workshop.wad)。请保留这些文件的相对位置。

1. 按 F5 后暂时不按方向键。出生点位于购买区和推动区，玩家自动进入传送区，落地后面向[控制面板门](../../build_qa/walk-trigger-1221/route/gate.png)。
2. 按住 W。走进一次性触发区后，门升起。继续前进，在[黄黑警示墙前](../../build_qa/walk-trigger-1221/route/clip.png)被不可见的 CLIP 挡住。按 Esc 退出。

## 实测条件与结果

以提交 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 加[原有工作区改动](../../build_qa/walk-trigger-1221/baseline.txt)为起点，原有 58 个修改和 23 个未跟踪文件，暂存区为空。Windows x64、MSVC 2022、C++20、Qt 6、CMake Ninja Release、GoogleTest。只运行本次新增的 5 个专项用例。最终[连续 3 轮均通过](../../build_qa/walk-trigger-1221/route.log)，共 15 次用例执行。

| 专项 | 验证结果 |
| --- | --- |
| 通行与触发 | 走过购买区、HINT 和单独的 AAATRIGGER 辅助块，触发开门，在 CLIP 前停下。原编辑场景保留原几何。 |
| 传送 | 按目标名找落点，站立落点为终点上方 37 单位，重设速度和朝向。挡住落点时不传送。双向传送区须离开再进入。 |
| 推动 | 检查持续推动、一次推动、初始关闭和 PLAYERCLIP。水平速度 200 时，10 次 0.01 秒步进移动约 20 个单位。 |
| F5 键盘操作 | 按住 W 进入传送区，按终点的 90 度朝向前进。退出后草稿修订号和原始字节保持一致。 |
| 固定合成工程 | 测试在窗口中按 F5，确认渲染器报告 Vulkan，检查落点及越过门后停在 Y 约 272 的位置。测试目录[未发现 OpenGL 文件](../../build_qa/walk-trigger-1221/modules.log)。 |

[第一次测试](../../build_qa/walk-trigger-1221/triggers.log)使用了快捷绑定列表之外的实体类，未成功建立场景。改为在测试草稿设置实体类后，[4 项通过](../../build_qa/walk-trigger-1221/zones.log)。[样例首次打开](../../build_qa/walk-trigger-1221/demo.log)因项目缺少必填字段失败，补齐空的 rad、bsp 字段后[5 项通过](../../build_qa/walk-trigger-1221/demo-check.log)。随后更换终点墙和侧墙材质，完成上述 3 轮验证。保留[配置](../../build_qa/walk-trigger-1221/config.log)、[初次构建](../../build_qa/walk-trigger-1221/initial-build.log)、[功能构建](../../build_qa/walk-trigger-1221/triggers-build.log)、[测试重建](../../build_qa/walk-trigger-1221/zones-build.log)和[样例构建](../../build_qa/walk-trigger-1221/demo-build.log)日志。

## 限制

只模拟部分行走、通行与触发效果。独立的普通墙、CLIP、PLAYERCLIP 和 NULL 实体积仍然阻挡玩家。购买、救援等区域不计算游戏任务，梯子区域可穿行，未模拟攀爬。推动区初始关闭时不会推动，未实现外部开关控制。传送以同名的第一个有效终点为准。不模拟完整游戏 DLL、多人行为或伤害。未启动游戏、编译 BSP、使用真实地图、打包或执行回归测试。未测帧率收益。

## 清理核验

已按[本轮清单](../../build_qa/walk-trigger-1221/rebuildable.csv)移除 459 个编译中间文件、测试程序及临时缓存，共 576,493,358 字节（549.79 MiB），清单残留 0 项。测试版主程序清理前后哈希一致，保留运行依赖、固定样例、截图与日志。

## 复现命令

使用仓库根目录和独立的新构建目录。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation;
$b='build_qa/walk-trigger-repeat'
New-Item -ItemType Directory -Force "$b/tmp","$b/route"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1';
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_TRIGGER_SHOTS="$pwd/$b/route"
& "$b/gams_ui_tests.exe" "--gtest_filter=WalkEntities.WalkThroughHelpersAndBuyZoneToTriggerDoorButNotThroughClip:WalkEntities.WalkTeleportUsesFeetFacingAndCannotLoopOrLandInsideSolid:WalkEntities.WalkPushMovesWithoutInputAndRespectsWallsAndFlags:WalkEntities.F5WalkIntoTeleportContinuesForwardInDestinationDirection:WalkEntities.F5DemoPushesToTeleportThenWalkingOpensGateAndStopsAtClip" --gtest_repeat=3
```
