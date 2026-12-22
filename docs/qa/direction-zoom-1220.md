# 2D 实体方向随缩放显示 · 2026-12-20

## 范围和方法

基线为 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 加[原工作区差异](../../build_qa/direction-zoom-1220/baseline.txt)，含 54 个修改和 21 个未跟踪文件，未暂存。使用 Windows x64、MSVC 2022、Qt 6、Ninja Release 和 GoogleTest。只测合成数据和仓库固定样例，未打开或改写真实地图，未启动游戏、编译 BSP 或打包发布。

截图中浅绿箭头的颜色为 RGB(183,255,149)。测试创建 9 × 9 个传送目的地，相邻间距 128，角度为 `-30 45 0`。在 1440 × 900 窗口里关闭文字，对顶视、正视、侧视分别发送滚轮事件。先缩至约 7%，再放大 8 格并缩回。另在相同视点把显示起点改成 5% 和 0，检查淡入与始终显示。草稿版本保持不变。选中门的测试独立检查侧视、3D 以及取消选择和清除 FGD 的行为。

## 实测

默认缩放环境，逐张读取截图里完整箭头颜色的像素数。半透明像素不计入，数字不是箭头支数。三张总览图均保留了绿色方块。另检查了相同缩放下的[淡入截图](../../build_qa/direction-zoom-1220/verify/topView-arrows-faded.png)，确认画面与隐藏状态不同。详见[像素统计](../../build_qa/direction-zoom-1220/colors.csv)。

| 视图 | 缩远，改前 | 缩远，改后 | 放大，改前 | 放大，改后 |
| --- | ---: | ---: | ---: | ---: |
| 顶视 | [1622](../../build_qa/direction-zoom-1220/before/topView-arrows-far.png) | [0](../../build_qa/direction-zoom-1220/verify/topView-arrows-far.png) | 2629 | [2629](../../build_qa/direction-zoom-1220/verify/topView-arrows-near.png) |
| 正视 | 1270 | 0 | 2390 | 2390 |
| 侧视 | 2450 | 0 | 2390 | 2390 |

- [改动前](../../build_qa/direction-zoom-1220/before.log)两项测试复现了总览仍有箭头。初次编译修正了测试变量与 Windows 宏重名的问题。[首轮回归](../../build_qa/direction-zoom-1220/after.log)和[首次高 DPI 测试](../../build_qa/direction-zoom-1220/dpi.log)发现门测试误把重新居中当作放大。改用反向滚轮回到近景，保留原有断言。
- [最终回归](../../build_qa/direction-zoom-1220/verify.log)通过 48 项，含旧 OpenGL 设置下的 Vulkan 视口、漫游和 BSP 浏览回归。日志记录设备为 NVIDIA GeForce RTX 5070。原有禁用项 `DISABLED_MdlGridMotion` 未运行。[语言与设置](../../build_qa/direction-zoom-1220/languages.log)通过 7 项，其中 1 项与第一组重复。共 54 个不同用例。
- [200% 缩放复测](../../build_qa/direction-zoom-1220/dpi-verify.log)通过 4 项。三个视图缩远后的箭头原色像素均为 0。200% 通过 Qt 环境变量模拟，未测跨屏切换。未评估帧率或顶点操作延迟。
- [配置](../../build_qa/direction-zoom-1220/config.log)、[程序构建](../../build_qa/direction-zoom-1220/final-build.log)、[测试重建](../../build_qa/direction-zoom-1220/verify-build.log)、[启动检查](../../build_qa/direction-zoom-1220/smoke.log)和[OpenGL 文件检查](../../build_qa/direction-zoom-1220/modules.log)均已完成。启动退出码为 0，测试目录中没有匹配 `*OpenGL*` 的文件。

## 清理核验

按[生成文件清单](../../build_qa/direction-zoom-1220/rebuildable.csv)移除 460 个编译中间文件、测试程序和临时缓存，按文件长度合计 575,404,665 字节（548.75 MiB）。其中 14 个分析器缓存等待本轮空闲编译服务退出后重试成功。保留测试版、依赖、截图和日志。[清理后启动检查](../../build_qa/direction-zoom-1220/smoke-clean.log)退出码为 0，程序哈希不变。

## 复现方法

在仓库根目录用 Windows PowerShell 与 VS 2022 x64 开发环境运行。下方以新的独立目录为例，避免覆盖本轮日志。两次测试的截图分别放在 verify 和 dpi-verify，默认比例和 200% 各运行一次。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation;
$b='build_qa/direction-zoom-repeat'
New-Item -ItemType Directory -Force "$b/tmp","$b/verify","$b/dpi-verify"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1';
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_LINK_SHOTS="$pwd/$b/verify"
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.*Grid*:EditorLayoutTest.*Teleport*:EditorLayoutTest.*Facing*:EditorLayoutTest.*FgdDoor*:EditorLayoutTest.*Direction*:EditorLayoutTest.SoundRange*:SoundRangeTest.*:EditorLayoutTest.TargetLink*:EditorLayoutTest.DenseTargetLinks*:EditorLayoutTest.Orthographic*:BrushSelection.*Direction*:BrushSelection.*Facing*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BspWorkspace.Vulkan*:BspTransfer.Vulkan*"
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.Language*:EditorLayoutTest.GridSizeAndDisplayChoicesSurviveReopening:EditorLayoutTest.DialogDisplayPreferencesSurviveCancelAndReopen"
& "$b/gams.exe" --smoke-test
$env:QT_SCALE_FACTOR='2'
$env:GAMS_LINK_SHOTS="$pwd/$b/dpi-verify"
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.GridDirectionsFollowNameZoomWithoutHidingTeleportMarkers:EditorLayoutTest.SelectedFgdDoorShowsDirectionUntilItsFgdIsRemoved:EditorLayoutTest.GridEntityNamesFadeByZoomAndRespectSettings:EditorLayoutTest.TeleportDestinationShowsGreenMarkerAndFacingInFourViews"
```
