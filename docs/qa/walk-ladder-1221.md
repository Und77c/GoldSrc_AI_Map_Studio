# F5 行走、梯子与机关专项 · 2026-12-21

## 试走方法

用[测试程序（已清理）](refine-1224.md#archive-walk-ladder-1221)打开[梯子与机关工程](../../tests/fixtures/room/walk-ladder.gams)。保留[合成地图](../../tests/fixtures/room/walk-ladder.map)、[网格纹理](../../tests/fixtures/room/grid.wad)与[面板和墙面纹理](../../tests/fixtures/wad/workshop.wad)的相对路径。

1. 按 F5，先不按方向键。出生点位于可穿行的购买区，推动区将玩家送进传送区，落地后面向[梯子](../../build_qa/walk-ladder-1221/route/ladder.png)。
2. 面朝梯子按住 W 爬到平台，走到[铁栅门和右侧控制台](../../build_qa/walk-ladder-1221/route/button.png)前。爬到一半可松开停住，按 S 下爬，按空格跳离。
3. 按 E，[栅门升起并提示按钮已触发](../../build_qa/walk-ladder-1221/route/gate-open.png)。按住 W 继续前进，在[黄黑警示墙前](../../build_qa/walk-ladder-1221/route/finish.png)被不可见的 CLIP 挡住。按 Esc 返回编辑器。

## 实测

基线为 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 加[工作区已有差异](../../build_qa/walk-ladder-1221/baseline.txt)，含 62 个已修改和 26 个未跟踪文件，无暂存。Windows x64，MSVC 2022、Qt 6、CMake Ninja Release、GoogleTest。只跑本次新增的 5 项专项。最终[普通缩放 3 轮](../../build_qa/walk-ladder-1221/route.log)和 [Qt 200% 缩放 1 轮](../../build_qa/walk-ladder-1221/dpi.log)共 20 次用例执行全部通过。窗口测试检查 F5 实际报告 Vulkan，测试目录[没有匹配 OpenGL 的文件](../../build_qa/walk-ladder-1221/modules.log)。

| 检查对象 | 测试结果 |
| --- | --- |
| 梯子与装饰 | 从正面爬上、停住、下爬、上平台、从上层退回梯子及跳离均通过。装饰梯架保留在预览场景中，行走时不会阻挡。 |
| 贴墙与混合面 | 在与实墙齐平的梯子上登顶。含 NOCLIP 面的合成固体保留可见面，F5 中可以穿过。编辑场景碰撞不变。 |
| 顶部和侧面 | 低天花板挡住上爬，侧向移出梯子后恢复重力并落地。 |
| 按钮与推动区 | 同时够到两个按钮时优先操作前方按钮，启动初始关闭的具名推动区。实墙挡住操作。 |
| 完整键盘试走 | 测试按 F5、W、E 和 Esc。检查传送落点、抵达上层、按键前停在门口、按键后通过和停在 Y 约 416 的位置。退出后原地图字节不变。 |

[初版专项](../../build_qa/walk-ladder-1221/ladder.log)通过后，为让控制台在门口可见而调整了样例。[调整后的首次自动试走](../../build_qa/walk-ladder-1221/panel.log)中门已打开，随后[镜头转向侧墙](../../build_qa/walk-ladder-1221/panel/finish.png)，未到达预定终点。最终窗口测试在独立测试设置中临时关闭鼠标转向，结束后恢复。未修改正常操作设置。保留[配置](../../build_qa/walk-ladder-1221/config.log)、[初次构建](../../build_qa/walk-ladder-1221/initial-build.log)、[梯子构建](../../build_qa/walk-ladder-1221/ladder-build.log)及[最终构建日志](../../build_qa/walk-ladder-1221/final-build.log)。

## 范围与限制

只测合成场景。行走中的假墙和水实体可穿行，未模拟游泳、完整游戏机关或多人规则。仅测试竖直梯子，未验证倾斜或多段相接的梯子。最终自动试走使用键盘，未覆盖鼠标转向时的所有路线。未运行回归测试、启动游戏、编译 BSP、改动真实地图或打包发布。

## 清理核验

按[本轮清单](../../build_qa/walk-ladder-1221/rebuildable.csv)清理 459 个编译中间文件、测试执行程序与缓存，合计 576,973,457 字节（550.24 MiB），清单残留 0 项。保留测试版、依赖、固定工程、截图和日志。主程序清理前后 SHA-256 一致。

## 复现命令

在仓库根目录使用独立的新测试目录。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation;
$b='build_qa/walk-ladder-repeat'
New-Item -ItemType Directory -Force "$b/tmp","$b/route","$b/dpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1';
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_LADDER_SHOTS="$pwd/$b/route"
& "$b/gams_ui_tests.exe" "--gtest_filter=WalkEntities.Ladder*:WalkEntities.F5LadderRoute*" --gtest_repeat=3
$env:QT_SCALE_FACTOR='2'
$env:GAMS_LADDER_SHOTS="$pwd/$b/dpi"
& "$b/gams_ui_tests.exe" "--gtest_filter=WalkEntities.Ladder*:WalkEntities.F5LadderRoute*"
```
