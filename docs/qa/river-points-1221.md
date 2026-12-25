# 弯曲河床五点控制专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-river-points-1221) · [S 形河床](../../build_qa/river-points-1221/final/s-river.png) · [右侧面板](../../build_qa/river-points-1221/final/quick-river.png) · [两倍缩放](../../build_qa/river-points-1221/highdpi/s-river.png)

## 测试条件

开工时检查 Git 状态与差异。基线 56a1d5b，原有 76 项未暂存改动、53 个未跟踪文件，无暂存差异。[初始状态和统计](../../build_qa/river-points-1221/baseline.txt)。使用项目中独立的 build_qa 工作区、Windows x64、VS 2022、MSVC、C++20、Qt 6 Widgets、CMake Ninja Release、GoogleTest。仅使用合成 MAP、临时对象库和固定测试样例。[配置](../../build_qa/river-points-1221/config.log)、[基础构建](../../build_qa/river-points-1221/build.log)、[界面构建](../../build_qa/river-points-1221/river-build.log)、[修正后构建](../../build_qa/river-points-1221/fixed-build.log)及[接缝专项构建](../../build_qa/river-points-1221/seam-build.log)成功。

## 实测

- [首轮](../../build_qa/river-points-1221/trial.log) 9 项中通过 8 项。RiverPointsPreserveBothJoinsWhileChangingChannelAndDepth 同时报告两个问题。测试直接比较了长度 768 和 256 的终点，修正为先沿 X 平移 512 再逐点比较。原先修改 2 号点的深度会让 3 号点之后 X=448 处的河底从 47 变到 48。原因是相邻线段共用插值切线。宽度和深度改用相邻控制点的中间值，保留中心线的平滑转弯。修正后验证宽度和深度在相邻控制点之外的顶面均不变。[复测 9 项通过](../../build_qa/river-points-1221/fixed.log)。
- [100% 缩放](../../build_qa/river-points-1221/final.log)连续三轮各 9 项通过，[200% 缩放](../../build_qa/river-points-1221/highdpi.log)一轮 9 项通过。覆盖河道模板、图上选点、单点恢复、重置、白点切换、异步预览、右侧常用面板、放置和撤销，以及共用编辑器的路面和斜坡。
- 最小复现案例位于 tests/integration/shape_library.cpp。长度 768、宽 288、高 96，S 形五点偏移依次为 −64、−96、0、96、64。2 号宽 125%、深 150%，4 号宽 75%、深 50%。两岸顶高 96，2 号点河底 Z=−12，4 号点河底 Z=60，对应深度 108 和 36 单位。读回 144 个顶面三角形，核对截面顶点、两端与直河床的七点接口，以及负高度处的白点升降。弹窗选取的 MAP 与指定参数生成结果逐字节相同，贴入草稿 144 块固体，无遗漏，一次撤销恢复原始字节。另在右侧面板生成长度 960 的非对称河床，验证放置基准为 (480, 0, 48)。
- 在 128 × 96 × 24、768 × 288 × 96、4096 × 2048 × 1024 三种尺寸下，结合 50% 和 150% 河宽、25% 和 200% 深度，检查六带接缝和凸体体积。越界偏移、宽度和深度被拒绝。默认弯段和直段拼接检查通过。[接缝专项](../../build_qa/river-points-1221/seam.log)另有 3 项通过。
- [Vulkan 专项](../../build_qa/river-points-1221/vulkan.log) 1 项通过。保存旧 OpenGL 偏好后，3D、F5 和切换地图后的 3D 均实际使用 Vulkan，显卡为 NVIDIA GeForce RTX 5070。[目录检查](../../build_qa/river-points-1221/modules.log)未发现文件名含 OpenGL 的模块。四份翻译 JSON 均可解析。

## 依据与未验证项

按 resources/tutorials/catalog.json 搜索曲线、地形和水体，再按 reading.json 中的 URL 与 SHA-256 核对本机缓存，阅读相关段落。以下为哈希前缀。[曲面建筑 3](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)（080dee4c8c37）讨论网格对齐，[地形](https://twhl.info/wiki/page/Tutorial:_Terrain)（72af26662b02）和[岩石地形](https://twhl.info/wiki/page/Vlatitude:_Alternative_rocks_and_desert_technique)（9f534135c581）说明三角分块与共用顶点，[水体](https://twhl.info/wiki/page/Tutorial:_Water)（4dfae7379223）说明水体和材质的制作。控制点与接缝结果来自项目合成测试。

本次只生成河床地形，水体需另加。其他尺寸受整数取整影响，未穷举所有组合。未对通行和性能作估算，未运行真实地图、游戏、HLDS、BSP 编译或全量回归，未打包或发布。

## 复现命令

在项目根目录使用新测试目录复现。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$b='build_qa/river-points-repeat'
New-Item -ItemType Directory "$b/tmp","$b/final","$b/highdpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
cmake --build $b -j 8 --target gams_tests
& "$b/gams_tests.exe" "--gtest_filter=TerrainSeam.*"
$filter='--gtest_filter=ShapeLibrary.RiverPoints*:ShapeLibrary.TerrainSectionsRiver*:ShapeLibrary.TerrainSectionsDialog*:ShapeLibrary.TerrainSectionsHaveValid*:ShapeLibrary.RoadPoints*:ShapeLibrary.FavoriteCheckboxes*:ShapeLibrary.CurvedRoad*'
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

保留[本轮可重建文件清单](../../build_qa/river-points-1221/rebuildable.csv)和[最终工作区状态](../../build_qa/river-points-1221/final-status.txt)。测试版 SHA-256 为 `0861FFDF8AB96943EC73DFB2B50D1707156146F84959F6F27905401198811AA6`。

已先保留报告、复现测试源码、日志及截图。核对项目内实际路径、链接属性、大小与写入时间后，移除 478 个本轮编译中间文件、测试工具和缓存。按删除前文件长度合计 626,126,694 字节（597.12 MiB），清单残留 0 项。测试版及运行依赖保留，程序哈希未变，19 个本地报告引用均可读取。已检查 Git 状态和差异，diff --check 通过，未暂存任何文件。
