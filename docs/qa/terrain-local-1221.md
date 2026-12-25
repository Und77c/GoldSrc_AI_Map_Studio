# 对象库局部起伏专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-terrain-local-1221) · [普通缩放截图](../../build_qa/terrain-local-1221/verified.png) · [200% 截图](../../build_qa/terrain-local-1221/highdpi.png) · [操作说明](../manual/objects.md#只让路面的一部分起伏)

## 条件和依据

在提交 `56a1d5b` 和[已有差异](../../build_qa/terrain-local-1221/baseline.txt)上构建。开始时有 64 个已修改文件和 33 个未跟踪文件，无暂存。Windows、Qt 6.8.1 Widgets、MSVC 2022 x64、CMake Ninja Release、GoogleTest。仅使用临时对象库和合成数据。

教程方面，查阅 catalog.json 中的 [TWHL《Terrain》](https://twhl.info/wiki/page/Tutorial:_Terrain)，按 reading.json 核对本机正文 SHA-256 为 `72af26662b020bbfd30baadf09cf902a62221052eed0426aa69c6ec88a795cbb`。原文关于三角切分、顶点升降和无效固体检查的段落用于设计调整流程。具体的点选择、步长和标识由本项目实现。

项目方面，旧版对象库在个人地形上对全部三角顶面重新计算高度。新流程由侧壁交点求出顶面各角，匹配三轴坐标相差不超过 0.0001 的共用角，只重写相关顶面。平路预设沿用三角地形分块，再拉平顶面。修改结果通过剪贴板重新解析后才用于预览和放置。

## 实测

[配置](../../build_qa/terrain-local-1221/config.log)、[基础构建](../../build_qa/terrain-local-1221/build.log)、[功能构建](../../build_qa/terrain-local-1221/terrain-build.log)和[测试构建](../../build_qa/terrain-local-1221/test-build.log)均完成。初次构建中的颜色参数类型警告已修正。[首次 5 项通过](../../build_qa/terrain-local-1221/trial.log)后，依据[初版截图](../../build_qa/terrain-local-1221/trial.png)补充正负标记。

[加标记后的构建](../../build_qa/terrain-local-1221/markers-build.log)与[界面截图](../../build_qa/terrain-local-1221/markers.png)。[弯路首测](../../build_qa/terrain-local-1221/markers.log)有 1 项失败。新断言误将整个文档的 sourceDigest 当作单块校验值，改为重新解析两个文档，逐字节比较未涉及固体的完整文本。样例保留在[专项测试源码](../../tests/integration/shape_library.cpp)。

[最终构建](../../build_qa/terrain-local-1221/verified-build.log)后，6 项对象库专项在[普通缩放 3 轮](../../build_qa/terrain-local-1221/verified.log)和[200% 缩放 1 轮](../../build_qa/terrain-local-1221/highdpi.log)共 24 次执行全部通过。截图来自 Qt 测试对话框，外观可能随主题变化。

- 平路 96 个三角柱的初始顶高为 32，两个共用点分别调整到 44 和 24，其余顶点高度不变。检查平移放置的顶点、底面、材质及整份撤销。
- 弯路先整体换造型，再抬高一处 5 单位。共用点一致，未涉及的固体字节一致，逐面贴图和映射轴不变。
- 对话框点选、连续抬高、改步长压低、恢复、切换条目中止旧预览、越过底面时保留上次结果、放置个人副本后源文件不变。截图里两点分别从 32 调到 48 和 20。
- [渲染器专项](../../build_qa/terrain-local-1221/vulkan.log)在旧 opengl 设置下，MAP 3D、F5 以及返回 3D 均报告 Vulkan，设备为 NVIDIA GeForce RTX 5070。测试目录[未找到 OpenGL 模块](../../build_qa/terrain-local-1221/modules.log)。

## 复现命令

在项目根目录另建空白 QA 目录。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$b='build_qa/terrain-local-repeat'
New-Item -ItemType Directory "$b/tmp"
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=ShapeLibrary.LocalRoad*:ShapeLibrary.TerrainRerolls*:ShapeLibrary.RerollButton*:ShapeLibrary.EveryTerrainPreset*'
$env:QT_SCALE_FACTOR='1'
$env:GAMS_ROAD_SHOT="$pwd/$b/verified.png"
& "$b/gams_ui_tests.exe" $filter --gtest_repeat=3
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
$env:QT_SCALE_FACTOR='2'
$env:GAMS_ROAD_SHOT="$pwd/$b/highdpi.png"
& "$b/gams_ui_tests.exe" $filter
```

## 估算与未验证

没有性能收益估算。只支持平底竖直三角柱拼成的形态，使用已有顶点，未加入任意位置细分或已放置路面的直接修改。未验证超密顶点、重叠多层路面、BSP 浏览、真实地图碰撞和游戏内效果。未启动游戏或 HLDS，未编译 BSP，未跑回归，未打包发布。

## 清理核验

按[本轮生成清单](../../build_qa/terrain-local-1221/rebuildable.csv)核对路径、大小和修改时间，逐文件清理编译中间产物、测试程序及缓存。首次清理后有 14 个编译缓存 DLL 暂时无法删除，复核后重试成功。共清理 459 个文件，按删除前文件长度合计 579,784,582 字节（552.93 MiB）。清单残留 0 项。保留测试版、运行依赖、日志和截图。清理前后 gams.exe 的 SHA-256 均为 `DAEC77E3241BA32EA417B967330E3CD42F7994BFBAF206A610A51EEBD742C6DA`。
