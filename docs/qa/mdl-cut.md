# 斜面和不规则凸固体局部切分测试

2026-12-18，`604fb60` 加已有工作区改动。MSVC 2022、Qt 6、CMake Ninja，Windows x64 Release。测试仅使用合成几何和仓库自带的 room 合成房间、GRID 贴图。保留[整面优化](mdl-slopes.md)的原有断言，新增 6 项切分测试。

## 实测

改动前先用原有算法运行首批 3 个切分用例，3 项均复现未切分。最终回归使用相同输入和新增的透入、三角形接触、双路径编译用例。

| 合成场景 | 输入三角面 | 输出三角面 | 可见部分验证 |
| --- | ---: | ---: | --- |
| 斜坡中央被较小斜坡盖住 | 16 | 20 | 外框 8 个三角面。投影面积 256 减去 64，实测 192 |
| 方块侧面被楔体端部盖住一半 | 20 | 18 | 另一半为一个三角形，实测面积 128，方向正确 |
| 五边形柱体与方块局部接触 | 28 | 25 | 剩余面积 96，接触平面上没有越界顶点 |

中央遮挡例关闭切分后为 14 个三角面，仍会剔除小斜坡被完全盖住的面。切分减少了被遮挡的表面积，可能增加三角形。窗口按输入和输出数量提示增减，没有根据面数估算帧率。

- 在 y=z 斜面上，用边长 8 的遮挡区域沿两个方向从 −8 到 16 每次移动 3 单位。81 个位置各有 256 个投影小格，共检查 20,736 个格心，逐格验证预期可见位置恰好保留一次，预期被遮挡位置为零次。同时核对投影总面积和三角形方向。
- 验证多个遮挡物、内部相交和静态世界仅贴合的差异。间隔 1/4096 和 0.00025 单位、仅边接触、同向重合、带掩码贴图、交点 UV 非整数时保留原面。另测设置禁用、旧标记和无效或重复的 `mdl_split`。
- 用本机已有的 SDHLT x64 分别编译两种转换时间的合成房间。回读交付的 `models/gams/frame.mdl`，逐三角形核对边框范围、朝向、面积和 UV。两个文件的 SHA-256 都为 `e5436c92838d1a48d76919da3ded6aef2e0696368411937d1eba931638f3ef26`。两次撤销均恢复原始 MAP 字节，源文件未改变。
- 界面和相关回归 52 项通过，其中 25 项 BrushMdl。核心回归 315 项通过，3 项因未配置 VHLT 跳过，另有 2 项原本禁用。主视口和 F5 使用 Vulkan，NVIDIA GeForce RTX 5070。本地保留的 `build_qa/mdl-cut/` 下有 `before.log`、`before.xml`、`ui.log`、`ui.xml`、`core.log`、`core.xml`。

## 边界

新建转换默认启用切分。先前保存的标记未指定该选项时沿用旧行为。只切分已验证的不透明凸固体之间能精确表示的重叠区域，原始固体不变。单面碎片及计算预算设有上限。非精确交点、贴图坐标需要舍入、网格不闭合或无法确定时宁可多留一些面。独立模型不互相切分。未测真实地图、游戏表现、OpenGL 或渲染器切换，未发布或打包程序。

## 复现

在项目根目录使用 x64 MSVC 2022 开发者 PowerShell。改动前过滤条件为 `BrushMdl.Split*`，当时仅加入前三个用于复现的用例。

```powershell
$qa = "$PWD/build_qa/mdl-cut"
$env:TEMP = $env:TMP = $qa
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa -j 10 --target gams_ui_tests gams gams_tests
$env:GAMS_MDL_COUNT = "128"
$env:GAMS_MDL_TEST_SDHLT = "$PWD/build_release/publish-beta21/verified-final/GAMS-0.1.0-beta.21-win-x64/compiler-toolsets/sdhlt/tools"
$env:GAMS_BRUSH_SDHLT = $env:GAMS_VIS_TEST_SDHLT = $env:GAMS_MDL_TEST_SDHLT
$env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/grid_73216.map"
Push-Location $qa
& ./gams_tests.exe '--gtest_output=xml:core.xml'
$env:GAMS_BRUSH_GRID = "$qa/../brush_stress/grid_16384.map"
& ./gams_ui_tests.exe '--gtest_filter=BrushMdl.*:MapEditor.F9IgnoresLegacyConverterSettings:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.LanguageResourcesHaveMatching*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BrushSelection.*:Mdl.*:MdlBrowser.*' '--gtest_output=xml:ui.xml'
Pop-Location
```

## 清理核验

按本轮独立目录中的 `cleanup.csv` 逐个检查路径并移除 428 个中间文件，按文件长度实测共 565,379,972 字节（539.19 MiB）。包括编译对象、静态库、生成的资源源文件和缓存。测试版、测试程序、两项运行时辅助程序和前两版主程序仍在。已核对本轮报告、日志、XML、Git 状态及差异。
