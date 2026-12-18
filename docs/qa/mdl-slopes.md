# MDL 斜面和不规则凸固体验证

2026-12-18，Windows x64，MSVC 2022、Qt 6、CMake Ninja Release。工作区基线为 `604fb60` 加本轮开始前的修改，含[长方体优化](mdl-faces.md)。测试文件和构建输出位于独立目录 `build_qa/mdl-slopes/`。只使用合成几何和仓库的测试样例。

## 实测

改动前先运行新增的两个几何测试，旧算法保留了全部内部面。改动后在相同输入上重跑。表中是三角面数量。

| 合成输入 | 改动前 | 改动后 | 核验 |
| --- | ---: | ---: | --- |
| 两个楔体沿 y=z 紧贴，合成立方体 | 16 | 12 | 交换顺序结果一致，关闭内部优化时为 16 |
| 切去一角的两个五边形柱体，内有小楔体 | 40 | 26 | 仅去掉两个五边形接触面和完全埋入的小楔体 |
| 楔体之间相隔 0.00025 单位 | 16 | 16 | 两个斜面都保留。改动后另测 1/4096 单位同样保留 16 个 |
| 斜面沿横向错开 1 或 16 单位 | 16 | 16 | 部分遮住和仅边接触时都保留 |
| 只选一个楔体，另一个作为静态世界遮挡物 | 8 | 6 | 只在勾选贴墙选项时减少，默认仍为 8 |

- 额外检查大小不同的相贴斜面。小面完全落在大面内时只去掉小面，大面的原始顶点不变。另测透明纹理、同向重合、缺面、顶点扰动和方块回归。未改动原有测试的断言。
- 本机已有的 SDHLT x64 编译合成房间，分别执行立即转换和编译时转换。回读交付目录内的 `models/gams/slopes.mdl`，六个外表面面积各 256 平方单位，方向和 UV 通过。两条路径的 SHA-256 均为 `e189941f9978345127864b67a9e21d55664d3b0207aa2bdba9d520212c636133`。撤销和源 MAP 字节校验通过。
- 界面及相关回归 46 项通过，其中 19 项为 BrushMdl。核心回归 315 项通过，3 项因未配置 VHLT 跳过，另有 2 项原本禁用。主视口和 F5 实测 Vulkan，NVIDIA GeForce RTX 5070。改动前的日志及 XML 为 `before.log`、`before.xml`，最终回归为 `ui.log`、`ui.xml`、`core.log`、`core.xml`，均在本轮构建目录保存。

## 边界

局部遮挡的斜面保持整面。对非长方体组合，必须有单个完整的不透明凸固体能确证遮挡，不合并多个局部遮挡物的覆盖区域。面环、凸性、闭合性或网格精度无法确认的组合直接跳过。静态世界只认贴合，独立模型互不剔除。验证以实际导出的网格为准。未测真实地图、游戏表现、OpenGL 或切换渲染器，未估算帧率收益。

## 复现命令

在项目根目录的 x64 MSVC 2022 开发者 PowerShell 中运行。改动前过滤条件为 `BrushMdl.Sloped*:BrushMdl.Irregular*`，当时只加入两个几何用例。

```powershell
$qa = "$PWD/build_qa/mdl-slopes"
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

本轮按独立构建目录中的 `cleanup.csv` 核对 432 个生成文件。清理对象文件、静态库、资源中间代码、小型几何探针和构建缓存。确认本轮启动的唯一 Roslyn 编译服务空闲后正常关闭，再核验分析器缓存。按文件长度合计移除 564,991,666 字节（538.82 MiB）。保留测试版、运行依赖、测试程序和报告。已复读三个测试日志及对应 XML，检查工作区状态和差异。
