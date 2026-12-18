# 固体转换 MDL 验证记录

2026-12-18，MSVC 2022 x64 Release，Qt 6，工程内独立测试构建。全部使用合成数据。

## 单个文件

用同一张 16×16 索引纹理，平移一组 16 单位宽的独立方块。各方块互不接触，不做面合并。每次生成二进制 Studio v10 文件，再用 GAMS 的 MDL 读取器逐块统计。

| 方块数 | 分块 | 顶点 | 三角形 | 文件字节 |
| ---: | ---: | ---: | ---: | ---: |
| 256 | 1 | 2,048 | 3,072 | 100,784 |
| 257 | 2 | 2,056 | 3,084 | 101,384 |
| 8,192 | 32 | 65,536 | 98,304 | 3,170,652 |
| 8,193 | 超限 | — | — | 拒绝生成 |

分块规则参考 [Valve Studio 格式定义](https://github.com/ValveSoftware/halflife/blob/master/engine/studio.h) 和 [The303 模型导出教程](https://the303.org/tutorials/gold_mdl.htm)。本导出器每块最多 2,048 个顶点、2,048 条法线、4,080 个三角形，单个文件最多 32 块。每个面的法线单独保存，块内相同坐标共享顶点。不同形状、接触关系和面数会改变可容纳的固体数。8,192 只适用于这组方块。

| 单独测试项 | 实测通过 | 实测拒绝 |
| --- | --- | --- |
| 单个长方体，贴图缩放 1 | 宽 8,192、32,768、65,535，各 2,356 字节 | 宽 65,536 |
| 同一长方体，贴图缩放 2 | 宽 65,536，2,356 字节 | 未继续增大 |
| 不同纹理数 | 100 | 101 |
| 1,024 × 1,024 纹理数 | 16 张，16,792,808 字节 | 17 张 |

长方体测试固定另外两边为 64 和 32，X 从负半宽向下取整开始。贴图坐标需要落在有符号 16 位整数范围内，整面只能按纹理周期平移。坐标偏移、轴向与贴图缩放都会影响结果。单文件纹理总量按 GAMS 读取器的 16,777,216 像素预算控制。以上分别触发不同边界，没有测出通用的最大文件字节数。

## 同一张地图中的多个模型

从 `tests/fixtures/room/room.map` 和 `grid.wad` 的临时副本出发，在房间里增加方块。分别做 128 个和 1,024 个方块两轮，每轮先合成一个模型，再撤销并按固体拆成独立模型。编辑器重新读取所有模型，核对实例数、三角形总数、位置和撤销后的草稿原文。

用本机已有 SDHLT v1.2.0 x64 完成 CSG、BSP、VIS、RAD，关闭自动嵌入纹理。读回交付的 `package/maps/level.bsp`，两轮分别得到 1 和 128、1 和 1,024 条不同的 `models/gams/*.mdl` 引用。每个模型都能从 `package/models/gams/` 打开，SHA-256 与工程原件一致。已撤销且没有引用的合并模型不会混入分开生成的结果。

1,024 是本轮多模型实测数量。未启动游戏或 HLDS，未测游戏的模型预缓存容量、实体上限、帧率和各模组对 `env_sprite` 加载 MDL 的支持。BSP 编译成功不能证明游戏可加载同等数量的模型。

## 复现

在项目根目录的 PowerShell 运行以下命令。将 `GAMS_MDL_TEST_SDHLT` 指向已有的 SDHLT x64 工具目录。未设置时，多模型交付测试使用模拟编译器，跳过真实 BSP 引用计数。

```powershell
$qa = (Resolve-Path build_qa/mdl-qa).Path
$env:TEMP = $env:TMP = $qa
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:GAMS_MDL_COUNT = "128"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushMdl.*:Mdl.*:MdlBrowser.*"
$env:GAMS_MDL_COUNT = "1024"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushMdl.SameMap*"
```

## 2026-12-18 · 两种转换时间

在现有 `build_qa/mdl-qa` 中增量构建 x64 Release 测试版。使用合成房间和原有的 SDHLT x64，未安装地图、启动游戏或 HLDS。以下为实测。

| 选中固体 | 输出方式 | 立即转换后 BSP 中的不同模型路径 | 编译时转换后 BSP 中的不同模型路径 | 对应 MDL 的 SHA-256 |
| --- | --- | ---: | ---: | --- |
| 128 | 合并 | 1 | 1 | 相同 |
| 128 | 逐个 | 128 | 128 | 全部相同 |
| 1,024 | 合并 | 1 | 1 | 相同 |
| 1,024 | 逐个 | 1,024 | 1,024 | 全部相同 |

- 右键默认立即转换，切换到编译时转换后不写模型，保留可编辑固体。撤销、重做、保存重开和整组改为同名立即转换通过。
- 模拟编译器验证了同图混用、CSG 单独运行、BSP 续编与旧快照重跑。标记后将方块沿 X 轴移动 64 单位，编译副本的原点为 `72 8 8`，源 MAP 仍保留固体。修改源文件后重跑旧快照，得到与原构建相同的 MDL 哈希。
- 模型名越界、重名和第二个固体缺纹理均会停止转换，未发布半批模型或交付包。主视口及 F5 实测使用 Vulkan。当前主程序未提供 OpenGL 切换，本轮未验证 OpenGL。
- 未测游戏内加载能力。表格只记录合成地图的编译结果，1,024 不是测得的上限。

复现时从工程目录运行。使用已有 SDHLT 工具目录，构建时使用本机已有的 MSVC 2022 和 CMake 配置。

```powershell
$qa = (Resolve-Path build_qa/mdl-qa).Path
$logs = (Resolve-Path build_qa/mdl-timing).Path
$env:TEMP = $env:TMP = $logs
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:GAMS_MDL_TEST_SDHLT = "$PWD/build_release/publish-beta21/verified-final/GAMS-0.1.0-beta.21-win-x64/compiler-toolsets/sdhlt/tools"
$env:GAMS_BRUSH_SDHLT = $env:GAMS_VIS_TEST_SDHLT = $env:GAMS_MDL_TEST_SDHLT
$env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/grid_73216.map"
cmake --build $qa -j 9 --target gams gams_tests gams_ui_tests
Push-Location $qa
& ./gams_tests.exe "--gtest_output=xml:$logs/core.xml"
$env:GAMS_BRUSH_GRID = "$qa/../brush_stress/grid_16384.map"
$env:GAMS_MDL_COUNT = "128"
& ./gams_ui_tests.exe '--gtest_filter=BrushMdl.*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.LanguageResourcesHaveMatching*:EditorLayoutTest.RetiredToolSettingsDoNotInjectAnFgd:BrushSelection.*:ViewPerformance.LargeStaticCacheAndOrderMatchUnculledAcrossSwitches' "--gtest_output=xml:$logs/ui.xml"
$env:GAMS_MDL_COUNT = "1024"
& ./gams_ui_tests.exe '--gtest_filter=BrushMdl.SameMapCombinedAndSeparateUndoAndBspDelivery' "--gtest_output=xml:$logs/mdl1024.xml"
Pop-Location
```

实测 UI 与相关回归 28 项通过，1,024 固体的加测通过。核心测试 314 项通过，3 项因未配置 VHLT 跳过，另有 2 项原本禁用。保留在本机 `build_qa/mdl-timing/` 的日志和 XML 报告分别以 `ui`、`mdl1024`、`core` 命名。

测试临时目录已自动移除。核对本轮构建记录后，清理 137 个中间文件及临时脚本，合计 425,544,042 字节（约 405.8 MiB，按文件长度统计）。保留测试版、测试程序和报告。
