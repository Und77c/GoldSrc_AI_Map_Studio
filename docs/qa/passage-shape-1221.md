# 内置通道分段造型专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-passage-shape-1221) · [操作说明](../manual/objects.md#调整隧道和洞穴的形状) · [测试源码](../../tests/integration/shape_library.cpp)

| 选择对象 | 普通缩放 | 200% 缩放 |
| --- | --- | --- |
| 拱形隧道 | [分段调整](../../build_qa/passage-shape-1221/final/edit-7.png) | [分段调整](../../build_qa/passage-shape-1221/highdpi/edit-7.png) |
| 洞穴通道 | [分段调整](../../build_qa/passage-shape-1221/final/edit-8.png) | [分段调整](../../build_qa/passage-shape-1221/highdpi/edit-8.png) |

## 实测

提交 `56a1d5b` 加[原工作区差异](../../build_qa/passage-shape-1221/baseline.txt)作为基线，73 个已修改文件和 36 个未跟踪文件，暂存为空。Windows、MSVC 2022 x64、Qt 6.8.1、CMake Ninja Release、GoogleTest。仅使用合成数据和临时对象库。执行[配置](../../build_qa/passage-shape-1221/config.log)、[基础构建](../../build_qa/passage-shape-1221/build.log)、[编辑器构建](../../build_qa/passage-shape-1221/editor-build.log)和[专项构建](../../build_qa/passage-shape-1221/test-build.log)。

[首次测试](../../build_qa/passage-shape-1221/trial.log)中 6 项通过，1 项失败。合成洞穴第一处抬高 4 单位时，站在 Y=4、Z=52.02 的角色碰撞盒向前延伸 16 单位，已经与上坡相交。正向行走停在 Y=4，反向回到入口时高度偏差约 1.18。复现用例为 `PassageProfilesWalkAcrossEditedAndOriginalSections`。修正时在靠洞口的调节点升降时给这一端增加 24 单位平地。保留原断言，并检查出生位置与接缝处没有阻挡。[重建](../../build_qa/passage-shape-1221/landing-build.log)后[7 项通过](../../build_qa/passage-shape-1221/landing.log)。[单独核对高 DPI 对话框](../../build_qa/passage-shape-1221/look.log)。

[最终构建](../../build_qa/passage-shape-1221/final-build.log)后，[普通缩放 3 轮](../../build_qa/passage-shape-1221/final.log)和 [200% 缩放 1 轮](../../build_qa/passage-shape-1221/highdpi.log)各执行 7 项，共 28 次通过。

- 几何检查逐一调整两种通道的五个位置。验证入口、出口和其余位置的顶点不变。每种通道另测 12 组交替偏移、宽度和高差，检查预览能解析、相邻断面顶点集合一致。拒绝越界参数。
- 在有上坡和下坡的形态后面拼接同款原形。用编辑器行走函数沿中线正反双向通过，时间步长 0.01 秒，检测途中高度和终点。保留原形对接通行和河床专项。
- 点选编号、随机造型、连续快速改值、单点复原、整体恢复、切换条目、放置撤销均已覆盖。截图中 2 号向左 32，宽度 125%，抬高 12。4 号向右 24，宽度 75%，下降 8。确认返回片段逐字节匹配，放置定位点与原形相同。
- 独立[旧 OpenGL 设置专项](../../build_qa/passage-shape-1221/vulkan.log)中，3D、F5 和返回 3D 均报告 Vulkan，设备 NVIDIA GeForce RTX 5070。测试目录[未发现 OpenGL 文件](../../build_qa/passage-shape-1221/modules.log)。

## 设计依据与限制

按 catalog.json 和 reading.json 的 URL 与 SHA-256 校验本机教程后阅读原文。以下标注哈希前缀。[TWHL 曲面建筑 3](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)（080dee4c8c37）介绍网格对齐。[地形](https://twhl.info/wiki/page/Tutorial:_Terrain)（72af26662b02）和[岩石地形](https://twhl.info/wiki/page/Vlatitude:_Alternative_rocks_and_desert_technique)（9f534135c581）介绍顶点升降和同步移动共用顶点。[凹形固体限制](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave)（71272c907001）说明平面相交的限制。这些经验用于设计分跨和共用断面，参数范围、平地长度与通行结果由项目实现和本轮合成测试确定。

本轮只处理对象库里的内置通道。拱形隧道调宽时，拱圈以路面为基准等比缩放。洞穴只横向缩放。已放置的固体和个人库副本不保留五点编辑参数。未逐一验证所有参数组合的通行性，特别是连续急弯。未做性能收益估算。未使用真实地图、编译 BSP、启动游戏或 HLDS，未验证 BSP 浏览、完整地图封闭和游戏内碰撞，未跑回归或打包发布。

## 复现命令

在项目根目录使用新的 QA 目录。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$b='build_qa/passage-shape-repeat'
New-Item -ItemType Directory "$b/tmp","$b/final","$b/highdpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=ShapeLibrary.Passage*:ShapeLibrary.TerrainSections*'
$env:QT_SCALE_FACTOR='1'
$env:GAMS_SECTION_SHOTS="$pwd/$b/final"
& "$b/gams_ui_tests.exe" $filter --gtest_repeat=3
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
$env:QT_SCALE_FACTOR='2'
$env:GAMS_SECTION_SHOTS="$pwd/$b/highdpi"
& "$b/gams_ui_tests.exe" $filter
```

## 清理核验

按[本轮生成清单](../../build_qa/passage-shape-1221/rebuildable.csv)核对项目内路径、链接属性、大小及修改时间。删除 446 个编译中间文件、测试程序和缓存，按删除前文件长度合计 579,314,445 字节（552.48 MiB）。清单残留 0 项。保留测试版、依赖、截图和日志。清理前后 gams.exe 的 SHA-256 均为 `E039EC4ACFE047C3688249AFEFBEF381B563E9FCEF183BE2D2D423781169BE9B`。已核对[最终工作区状态](../../build_qa/passage-shape-1221/final-status.txt)和 Git 差异。
