# 弯曲路面和斜坡五点控制专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-road-points-1221) · [S 形路面](../../build_qa/road-points-1221/final/s-road.png) · [S 形斜坡](../../build_qa/road-points-1221/final/s-ramp.png) · [右侧面板](../../build_qa/road-points-1221/final/quick-road.png) · [两倍缩放](../../build_qa/road-points-1221/highdpi/s-road.png)

## 条件

基线 56a1d5b，开工时查看 Git 状态和差异。保留原有 74 项未暂存改动、40 项未跟踪文件，无暂存差异。[基线记录](../../build_qa/road-points-1221/baseline.txt)。本次仅在独立 build_qa 目录编译，使用 MSVC 19.44、VS 2022、C++20、Qt 6 Widgets、CMake Ninja Release、GoogleTest。仅运行指定专项，使用合成 MAP、临时对象库和项目已有测试样例。[配置](../../build_qa/road-points-1221/config.log)、[基础构建](../../build_qa/road-points-1221/build.log)、[控制点构建](../../build_qa/road-points-1221/road-build.log)、[布局构建](../../build_qa/road-points-1221/layout-build.log)、[最终增量构建](../../build_qa/road-points-1221/pages-build.log)均成功。

## 实测

- [首轮 7 项通过](../../build_qa/road-points-1221/trial.log)。检查[初版截图](../../build_qa/road-points-1221/trial/s-ramp.png)发现切换路线控制点和局部起伏时窗口变高。先尝试调整隐藏顺序，随后增加窗口高度断言。[复现日志](../../build_qa/road-points-1221/layout.log)记录 6 项通过、1 项失败。两种道路的窗口均从 650 增至 835 逻辑像素，超出 698 的断言上限。[失败样例](../../build_qa/road-points-1221/layout/s-ramp.png)保留。改用同一 QStackedWidget 显示两页，同一断言[复测通过](../../build_qa/road-points-1221/pages.log)。复现用例为 ShapeLibrary.RoadPointsDialogSelectsBothChartsResetsAndPlacesCurrentProfile。
- [普通缩放 3 轮](../../build_qa/road-points-1221/final.log)和[两倍缩放 1 轮](../../build_qa/road-points-1221/highdpi.log)每轮均为 7 项通过，合计 28 次通过。两种道路均用上下两张图选点，验证修改、单点恢复、全体重置、切换页面、过紧内弯禁止放置和恢复。选中 S 形，2 号点左偏 64、宽 125%、升 48，4 号点右偏 64、宽 75%、降 36。确认选取的 MAP 与指定参数生成结果逐字节一致，放置后一次撤销恢复原始草稿。常用面板另测 18 段自定义 S 路面，快速改动后比对最终预览。
- 生成器组合测试覆盖 6、12、17、32 段与 −12°、0°、12° 共 12 种 S 路面组合。对照未加控制点的基线，路口顶面坐标不变，中间控制点按照对应宽度、高差和偏移生成。重复检查分块接缝、凸体体积和 MAP 读回顶点。另测左右 90° 圆弧及越界参数。既有局部起伏、通道造型、原始坡度、各预设放置和撤销通过。
- [Vulkan 专项](../../build_qa/road-points-1221/vulkan.log) 1 项通过。保存旧版 OpenGL 偏好后，3D 视口、F5 和切换地图后的 3D 视口实际均为 Vulkan，显卡 NVIDIA GeForce RTX 5070。[目录检查](../../build_qa/road-points-1221/modules.log)未发现文件名含 OpenGL 的模块。四份翻译 JSON 均可解析。

## 教程与项目证据

按 resources/tutorials/catalog.json 检索曲面和地形主题，再用 reading.json 的 URL 与 SHA-256 核对本机缓存并阅读原文。以下列哈希前缀。[TWHL 曲面建筑 1](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_1)（7b18f56076d7）与[曲面建筑 3](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)（080dee4c8c37）讨论曲线顶点和网格对齐。[地形](https://twhl.info/wiki/page/Tutorial:_Terrain)（72af26662b02）与[岩石地形](https://twhl.info/wiki/page/Vlatitude:_Alternative_rocks_and_desert_technique)（9f534135c581）讲解三角形和共享边。项目采用整数断面、分段三次插值和接缝检查。控制点范围、两端坐标与上述测试结论来自项目代码及合成样例。

## 估算与未验证

基础坡度按圆弧弦长或直线长度计算。局部高差、横向偏移和格点取整会改变各段实际坡度。局部宽度按基准横断面计算。未穷举全部参数，未在真实地图、游戏、HLDS 或 BSP 编译流程中测试通行和性能。未执行全量回归或打包发布。

## 复现命令

从项目根目录使用新的测试目录。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$b='build_qa/road-points-repeat'
New-Item -ItemType Directory "$b/tmp","$b/final","$b/highdpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=ShapeLibrary.RoadPoints*:ShapeLibrary.CurvedRoad*:ShapeLibrary.FavoriteCheckboxes*:ShapeLibrary.EveryTerrainPreset*:ShapeLibrary.PassageEditor*:ShapeLibrary.LocalRoadDialog*'
$env:QT_SCALE_FACTOR='1'
$env:GAMS_SECTION_SHOTS="$pwd/$b/final"
& "$b/gams_ui_tests.exe" $filter --gtest_repeat=3
$env:QT_SCALE_FACTOR='2'
$env:GAMS_SECTION_SHOTS="$pwd/$b/highdpi"
& "$b/gams_ui_tests.exe" $filter
$env:QT_SCALE_FACTOR='1'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
```

## 清理核验

保留[可重建文件清单](../../build_qa/road-points-1221/rebuildable.csv)和[最终工作区状态](../../build_qa/road-points-1221/final-status.txt)。测试版 SHA-256 为 `6D8788D6B717E4DBA3E6320E72B5DB3D21E6E40F4F88994DC16A3049453B4E6C`。

清理前保留报告、测试日志、截图和复现用例。核对实际目录、链接属性、文件清单、大小和最后写入时间后，移除本轮生成的 456 个编译中间文件、测试工具和缓存。按删除前文件长度合计 584,761,748 字节（557.67 MiB），清单残留 0 项。测试版和依赖保留，程序哈希未变，报告引用的 22 个本地文件均可读取。已核验 Git 状态和差异，diff --check 通过，未暂存改动。
