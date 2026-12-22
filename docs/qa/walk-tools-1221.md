# F5 行走预览隐藏工具面 · 2026-12-21

## 范围

使用提交 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 和[工作区原有差异](../../build_qa/walk-tools-1221/baseline.txt)作为起点。已有 55 个修改、22 个未跟踪文件，无暂存。仅构建 Windows x64 测试版，使用 MSVC 2022、Qt 6、CMake、GoogleTest 与 Vulkan。实测设备为 NVIDIA GeForce RTX 5070。

按完整名称匹配，忽略大小写。F5 的绘制同时使用编辑器已有四组分类和仅行走时启用的额外分类。工具面不会裁掉同位置的普通面。没有改写 MAP、实体触发、行走碰撞、光照计算、编辑器透明设置或 BSP 显示规则。

| 类别 | F5 隐藏的面 |
| --- | --- |
| 原有四组 | NULL、NODRAW、SOLIDHINT、HINT、SKIP、CLIP、PLAYERCLIP、MONSTERCLIP、AAATRIGGER、TRIGGER |
| 辅助与碰撞 | BEVEL、ORIGIN、BEVELBRUSH、CLIPBEVEL、CLIPBEVELBRUSH、CLIPHULL1、CLIPHULL2、CLIPHULL3、NOCLIP、NULLNOCLIP、BOUNDINGBOX |
| 其他工具 | BLACK_HIDDEN、CONTENTEMPTY、CONTENTWATER |

## 实测结果

- [专项测试](../../build_qa/walk-tools-1221/verify.log)和 [Qt 200% 缩放](../../build_qa/walk-tools-1221/dpi.log)各通过 2 项。Vulkan 像素测试检查 24 个工具名称与 CLIPBOARD、ORIGIN2、SKY、!WATER 四个可见对照。分别用静态缓存和逐帧绘制，切换显示条件并重复绘制。验证整块 CLIP 仍阻挡玩家、混合贴图按面判断、ORIGIN 与墙面完全重叠时墙面保留。
- 编辑器用合成地板、玩家起点和固定 WAD 里的 GAMS_RELAY 墙面。前方加入没有对应图片的 cLiP 挡板，[编辑时](../../build_qa/walk-tools-1221/verify/editor-clip-stream.png)可见缺图方格，[F5 中](../../build_qa/walk-tools-1221/verify/walk-clip-stream.png)墙面采样区与[无挡板时](../../build_qa/walk-tools-1221/verify/walk-wall.png)逐像素相同。[退出 F5 后](../../build_qa/walk-tools-1221/verify/restored-stream.png)恢复原画面。分别验证关闭和开启特殊纹理透明时进入行走。画面对比排除帧率等文字，[整图哈希](../../build_qa/walk-tools-1221/images.log)另存。
- [相关回归](../../build_qa/walk-tools-1221/regression.log)运行 155 项，通过 154 项。行走碰撞、门和触发器、编辑器透明、共面、旧 OpenGL 设置下的 Vulkan 视口与 BSP 浏览测试通过。三个默认禁用的测试未运行。
- 唯一失败为 `EditorLayoutTest.WalkFpsCountsFreshFramesAndResetsBetweenSessions`。停止主动刷新后，等待标签在 3 秒内显示 0 FPS 超时。[本次版本](../../build_qa/walk-tools-1221/fps.log)与[旧测试版 vk-smooth-1220](../../build_qa/walk-tools-1221/fps-existing.log)各重复 5 次，均有 4 次超时。旧版也可复现，原因未确定。未调整帧率逻辑和原测试断言。
- [初测](../../build_qa/walk-tools-1221/before.log)记录旧绘制代码漏掉额外工具面。首次界面测试因地板纹理不在样例 WAD 内提前结束，改用库内纹理。[首次增量构建测试](../../build_qa/walk-tools-1221/focus.log)未及时监听初始渲染器，并发现重叠面缺失。改为显示窗口前开始监听，重新编译引用共面代码的 view_performance.cpp 测试对象后，两项专项通过。保留[配置](../../build_qa/walk-tools-1221/config.log)、[初次构建](../../build_qa/walk-tools-1221/initial-build.log)、[应用构建](../../build_qa/walk-tools-1221/new-build.log)和[重建日志](../../build_qa/walk-tools-1221/verify-build.log)。
- [启动自检](../../build_qa/walk-tools-1221/smoke.log)退出码为 0，[测试目录](../../build_qa/walk-tools-1221/modules.log)未发现名称含 OpenGL 的文件。只使用合成场景和项目固定样例。未测试真实地图、编译器最终输出和全部光照效果。未编译 BSP、启动游戏或打包发布。

## 清理核验

按[本轮清单](../../build_qa/walk-tools-1221/rebuildable.csv)删除 459 个编译中间文件、测试程序和缓存，文件长度合计 575,776,343 字节（549.10 MiB），清单无残留。保留程序、依赖、报告、截图与日志。[清理后启动检查](../../build_qa/walk-tools-1221/smoke-clean.log)退出码为 0，主程序哈希未变。

## 复现命令

从仓库根目录进入 VS 2022 x64 开发环境，示例另建测试目录以保留现有日志。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation;
$b='build_qa/walk-tools-repeat'
New-Item -ItemType Directory -Force "$b/tmp","$b/verify","$b/dpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1';
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_WALK_TOOL_SHOTS="$pwd/$b/verify"
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.WalkHidesToolWallsWithoutChangingTheEditorOrCollision:VulkanWalkTools.*"
Remove-Item Env:GAMS_WALK_TOOL_SHOTS
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.*Walk*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorWalkControls.*:WalkEntities.*:VulkanWalkTools.*:VulkanToolTransparency.*:VulkanCoplanar.*:VulkanMixedOverlap.*:VulkanPreview.*Walk*:*/BrushRendererTest.ToolFacesBlendBackToFrontAndRemainPickable/*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:EditorLayoutTest.ClassicCommandBarChangesPixelsVisibilityAndExports"
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.WalkFpsCountsFreshFramesAndResetsBetweenSessions" --gtest_repeat=5
& "build_qa/vk-smooth-1220/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.WalkFpsCountsFreshFramesAndResetsBetweenSessions" --gtest_repeat=5
& "$b/gams.exe" --smoke-test
$env:QT_SCALE_FACTOR='2'
$env:GAMS_WALK_TOOL_SHOTS="$pwd/$b/dpi"
& "$b/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.WalkHidesToolWallsWithoutChangingTheEditorOrCollision:VulkanWalkTools.*"
```
