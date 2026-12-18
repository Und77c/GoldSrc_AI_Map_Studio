# 固体转 MDL 隐藏面验证

2026-12-18，基于 `604fb60` 和任务开始时已有的工作区修改。Windows x64、MSVC 2022、Qt 6、CMake Ninja Release。只用测试代码合成的固体和仓库自带的合成房间、GRID 贴图。本次没有安装地图、运行游戏或 HLDS，也没有生成发布包。

## 实测

先将两项新测试加入改动前的导出器。两项都失败，文件回读显示完整贴合和半面贴合都导出了 24 个三角面。改动后用同一组方块和同一读取器检查面数、位置、朝向与贴图坐标。

| 条件 | 优化前 | 优化后 | 额外核验 |
| --- | ---: | ---: | --- |
| 两个 16 单位方块相贴，合并 | 24 | 20 | 中间平面无三角形，外壳面积为 2,560 平方单位 |
| 接触面只遮住一半 | 24 | 22 | 外露条带保留，方向和世界贴图坐标一致。切边 UV 有小数时保留原面 |
| 两者间隔 0.00025 单位 | 24 | 24 | 两面保留 |
| 两个紧贴方块分别生成 | 24 | 24 | 各 12 个，不跨模型剔除 |
| 额外勾选贴地，合并 | 24 | 16 | 两种时机交付的模型逐字节相同 |
| 标记后将地面下移 1 单位 | 24 | 20 | 编译时恢复两个底面 |

- 24 个整数坐标的交错方块逐个检查六个方向。以一个单位的网格划分表面，用外侧相邻网格是否被占据独立判断，1,693 个外露面格全部保留。另测角边接触、多个遮挡物、完全包裹、重复方块、斜面、透明、水和工具纹理。
- 使用本机已有 SDHLT x64 编译 `tests/fixtures/room/room.map` 的临时副本。两个时机分别校验 BSP 中的引用及交付目录 `models/gams/bench.mdl`，SHA-256 均为 `9cc89b952f50346d8d79f6b33938da02458b332b20b64a97079018b910626766`。另测 128 个分离方块，两种时机合并和拆分均分别得到 1 个和 128 个路径。
- 模拟编译器覆盖选项组合、撤销、原文件保护、旧标记、非法设置、改动后重算、快照重播和失败回滚。右键窗口检查默认开关和统计显示。主视口及 F5 日志确认 Vulkan，NVIDIA GeForce RTX 5070。
- 相关界面回归 43 项通过，含 16 项 BrushMdl。核心回归 315 项通过，3 项需本机 VHLT 的测试跳过，2 项原本禁用。初次增量链接时一个测试对象仍引用旧签名，单独重编该对象后通过。
- 本地保留记录位于 `build_qa/mdl-faces/`。改动前为 `before.log` 和 `before.xml`，最终验证为 `core.log`、`core.xml`、`final-ui.log`、`final-ui.xml`。嵌入更新后的操作说明后又通过同一组 43 项测试，见 `embedded-ui.log` 与 `embedded-ui.xml`。测试源码保留了复现用的合成输入。

## 边界

只处理坐标轴对齐、完整且不透明的长方体。无法确定覆盖、需要切成多块或可能改变贴图对齐时，宁可多留面。默认只优化同一模型内部。外部遮挡只检查贴紧的静态世界固体，模型离开原处需重新生成。三角面计数只描述几何量。真实地图、游戏帧率、加载时间、OpenGL 和渲染器切换未验证，无性能估算。

## 复现

在项目根目录的 x64 MSVC 2022 开发者 PowerShell 运行。以下路径使用本机已有的依赖和编译器。首次复现改动前结果须使用加入前两项新测试、尚未接入优化的原工作区。

```powershell
$qa = "$PWD/build_qa/mdl-faces"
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
& ./gams_ui_tests.exe '--gtest_filter=BrushMdl.*:MapEditor.F9IgnoresLegacyConverterSettings:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.LanguageResourcesHaveMatching*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BrushSelection.*:Mdl.*:MdlBrowser.*' '--gtest_output=xml:final-ui.xml'
Pop-Location
```


## 清理核验

按本轮独立构建目录中的 `cleanup.csv` 逐文件核对，438 个生成文件已移除，按文件长度实测共 565,541,071 字节（539.34 MiB）。包括对象文件、静态库、生成的资源源码和临时缓存。保留主程序、测试程序、运行依赖和上述报告。已复读 XML 与日志并通过 `git diff --check`。
