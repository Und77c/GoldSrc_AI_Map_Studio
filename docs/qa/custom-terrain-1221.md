# 自制地形识别和修改专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-custom-terrain-1221) · [保存选区](../../build_qa/custom-terrain-1221/verified/detect.png) · [自制山路](../../build_qa/custom-terrain-1221/verified/custom.png) · [右侧面板](../../build_qa/custom-terrain-1221/verified/quick-custom.png) · [旧河床](../../build_qa/custom-terrain-1221/verified/legacy-river.png) · [隧道](../../build_qa/custom-terrain-1221/verified/custom-tunnel.png) · [洞穴](../../build_qa/custom-terrain-1221/verified/custom-cave.png) · [两倍缩放](../../build_qa/custom-terrain-1221/verified-2x/custom.png)

## 条件与范围

开工时检查 Git 状态与 diff。基线 56a1d5b，原有 79 项未暂存修改和 56 个未跟踪文件，无暂存修改，保留原工作区。[初始清单及统计](../../build_qa/custom-terrain-1221/baseline.txt)与[交付清单](../../build_qa/custom-terrain-1221/final-status.txt)。仅在独立 build_qa/custom-terrain-1221 构建，使用 Windows x64、VS 2022 MSVC 19.44、C++20、Qt 6 Widgets、CMake Ninja Release 和 GoogleTest。样例来自合成固体、临时对象库和项目测试数据。[配置](../../build_qa/custom-terrain-1221/config.log)、[初始构建](../../build_qa/custom-terrain-1221/first-build.log)、[翻译资源与地形构建](../../build_qa/custom-terrain-1221/depth-build.log)、[最终构建](../../build_qa/custom-terrain-1221/verified-build.log)。程序 SHA-256 为 `A4EFB930F1CE2C20F972B120FB35A3630085FABE885BFD9B47C3CFC0AAA2071E`。

## 实测

- [首轮 11 项中 9 项通过](../../build_qa/custom-terrain-1221/trial.log)。256 × 288 的直河床沿短轴延伸，原先只检查长轴，误判为斜坡。改为在两个方向检查河谷。偏离地图原点的路面重复扣除中心，宽度调整后 2、4 号点的中心为 48 和 80。修正后为 32 和 96，宽度分别为 160 和 96，顶高 48 和 24。[修正后 13 项通过](../../build_qa/custom-terrain-1221/update.log)。
- [手搭固体](../../build_qa/custom-terrain-1221/solid.log)与[深度和宽度复测](../../build_qa/custom-terrain-1221/depth.log)。一块 128 × 384 × 16 的地板可识别为路面，补齐两壁和顶部识别为隧道，方块保持普通对象。矩形通道的宽度与高度独立，抬高 16 且加宽至 125% 后，原高 16 的地板顶高为 32。把平底三角路面手动指定为河床，2 号点深度调为 150%，河底由 32 降至 24，两岸仍为 32。
- [首轮通道预览](../../build_qa/custom-terrain-1221/final/custom-cave.png)显示宽洞穴默认用了 X 轴。改为优先比较两端共面的洞口边界，补充隧道、洞穴纵向 Y 断言，复测轴切换、换个造型、还原模板和原始片段一致性。
- 最终 [100% 三轮](../../build_qa/custom-terrain-1221/verified.log)和 [200% 一轮](../../build_qa/custom-terrain-1221/verified-2x.log)每轮均通过 18 项。六个 CustomTerrain 用例覆盖十种来源的识别和变形、手工实体与贴图、无标记选区、保存时覆盖识别结果、同名隔离、勾选常用、右侧改参、最新预览与放置结果一致、撤销、普通对象与旧文件只读兼容。其余检查覆盖共用控制点、分类、局部起伏、异步取消和原件保护。最小样例保留在 [GoogleTest 源码](../../tests/integration/shape_library.cpp)。
- [Vulkan 专项](../../build_qa/custom-terrain-1221/renderer.log)通过 1 项。旧渲染偏好为 OpenGL 时，3D、F5 与切换地图后的 3D 均记录 Vulkan 和 NVIDIA GeForce RTX 5070。[目录检查](../../build_qa/custom-terrain-1221/modules.log)未发现文件名含 OpenGL 的模块。英、日、韩、俄四份 JSON 均能解析，本轮涉及的 21 个界面词条均存在。

## 教程依据与限制

按 resources/tutorials/catalog.json 检索，依据 reading.json 的 URL 和 SHA-256 核对离线原文后阅读。哈希以下列前缀标识。[曲面建筑 3](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)（080dee4c8c37）讨论曲线顶点与网格对齐，[地形](https://twhl.info/wiki/page/Tutorial:_Terrain)（72af26662b02）和[岩石地形](https://twhl.info/wiki/page/Vlatitude:_Alternative_rocks_and_desert_technique)（9f534135c581）讨论三角分块与共用顶点。上述识别和几何数据来自本项目合成测试。

识别基于原有标记和形状，不能保证任意组合都识别正确。手动设置类型保留固体结构，不会自动开洞。控制点按 X 或 Y 轴切片，折返路线建议分段。斜面通道为保持面共面，局部加宽时高度可联动。白点功能限共用平底的三角地形。未估算识别率、性能或可通行性。未穷举参数、验证真实地图和游戏内表现、启动游戏或 HLDS、编译 BSP、执行全量回归、打包或发布。

## 复现命令

在项目根目录使用新的空目录复现，保留现有测试版。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$b='build_qa/custom-terrain-repeat'
New-Item -ItemType Directory "$b/tmp","$b/verified","$b/verified-2x" | Out-Null
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=ShapeLibrary.CustomTerrain*:ShapeLibrary.LocalRoadDialog*:ShapeLibrary.RerollButton*:ShapeLibrary.PanelSaves*:ShapeLibrary.Favorite*:ShapeLibrary.Categories*:ShapeLibrary.Reopened*:ShapeLibrary.Revisiting*:ShapeLibrary.PendingPreview*:ShapeLibrary.RoadPointsDialog*:ShapeLibrary.RiverPointsPick*:ShapeLibrary.PassageEditor*'
$env:QT_SCALE_FACTOR='1'
$env:GAMS_SECTION_SHOTS="$pwd/$b/verified"
& "$b/gams_ui_tests.exe" $filter --gtest_repeat=3
$env:QT_SCALE_FACTOR='2'
$env:GAMS_SECTION_SHOTS="$pwd/$b/verified-2x"
& "$b/gams_ui_tests.exe" $filter --gtest_repeat=1
$env:QT_SCALE_FACTOR='1'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
```

## 清理核验

保存报告、截图、日志、测试版和运行依赖后，按[本轮可重建文件清单](../../build_qa/custom-terrain-1221/rebuildable.csv)逐个核对路径、文件大小、时间及链接属性，限制在该测试工作区。

实测移除本轮编译中间文件、临时缓存和测试工具共 448 个，合计 588,875,071 字节（561.60 MiB），清单剩余 0 项。25 个本地引用均可读。测试版哈希未变化，Qt 运行依赖已保留。Git 差异检查通过，无新增暂存内容。
