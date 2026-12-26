# F9 运行地图窗口紧凑布局 · 2026-12-26

基线为 `cdc7f4c` 加本轮开始时的工作区，含上一轮的[参数列表](parameter-list-1226.md)。保留原有改动。Windows x64、MSVC 2022、CMake Ninja Release、Qt 6 Widgets、GoogleTest。隔离偏好，用合成命令和工具组验证对话框。

## 实测

同一测试选择 HLTools 的 CSG，勾选 `-noclip` 和 `-brushunion`，把阈值更新为 0.25。对比 Qt 抓取的客户区截图，不含系统标题栏。下表为实际图片像素。100% 缩放时高度减少 240 像素，按宽高计算，面积减少 38.9%。

| Fusion 深色 | 上一版 | 本轮 |
| --- | --- | --- |
| 100% | [750 × 719](../../build_qa/parameter-list-1226/fusion/expert-checks.png) | [688 × 479](../../build_qa/compact-f9-1226/width/expert-checks.png) |
| 150% | [1128 × 1104](../../build_qa/parameter-list-1226/fusion150/expert-checks.png) | [1035 × 728](../../build_qa/compact-f9-1226/width150/expert-checks.png) |

命令列表兼作选择器和预览，阶段模式和排序按钮在上方，参数及说明在列表下方。未勾选时可先调整数值再勾选，不再同时显示添加按钮。只在需要命名时显示输入框，文件检查和复制共用一行，底部选项排成两列。专家模式隐藏重复的运行顺序，遇到错误、未选阶段或有复制任务时仍显示摘要。

初版[截图](../../build_qa/compact-f9-1226/first/expert-checks.png)出现控件重叠，旧断言未发现。改为按字体留出四条命令的高度，限定单行输入框高度。补测更新数值后的控件边界、双列位置、列表末项、方案命名取消与回车、无效路径提示。检查[普通模式](../../build_qa/compact-f9-1226/width/run-normal.png)、[RAD 说明](../../build_qa/compact-f9-1226/width150/expert-rad.png)和[Windows 默认样式](../../build_qa/compact-f9-1226/native/expert-checks.png)。

## 复现及结果

在仓库根目录运行[构建脚本](../../build_qa/compact-f9-1226/build.cmd)和[测试脚本](../../build_qa/compact-f9-1226/test.ps1)，使用[专项源文件配置](../../build_qa/compact-f9-1226/focus.cmake)。以下命令使用新日志名称，保留实测记录。

```powershell
$d='build_qa/compact-f9-1226'
& "$d/build.cmd" gams gams_ui_tests
$focus='CompileOptions.ExpertChecks*:CompileOptions.StageOutputChecks*:CompileOptions.NormalAndExpert*'
& "$d/test.ps1" repeatNative $focus
$env:QT_STYLE_OVERRIDE='Fusion'
& "$d/test.ps1" repeat 'CompileOptions.*:EditorLayoutTest.CompilerManualMatchesParameterPickerForEveryStage:EditorLayoutTest.LanguageCompilerHelpAndStatusMessagesUseTheSelectedLanguage:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp'
& "$d/test.ps1" repeat150 $focus 1.5
```

[构建成功](../../build_qa/compact-f9-1226/width-build.log)，保留[本地测试版](../../build_qa/compact-f9-1226/gams.exe)。[专项测试 23/23 通过](../../build_qa/compact-f9-1226/width.log)，含编译窗口、编译器帮助、五种语言的手册和词条核对。另在 [150% 缩放](../../build_qa/compact-f9-1226/width150.log)和 [Windows 默认样式](../../build_qa/compact-f9-1226/native.log)各复测 4/4 通过。逻辑尺寸见 [100% XML](../../build_qa/compact-f9-1226/width.xml) 和 [150% XML](../../build_qa/compact-f9-1226/width150.xml)。

## 未验证

未逐屏验证所有系统字体、语言、历史配置和分辨率。未使用真实地图或实际 GoldSrc 编译器，未启动游戏或 HLDS，未运行全量回归，未打包发布。没有估算性能变化。

## 清理

核对本轮新建的 `build_qa/compact-f9-1226` 文件清单并排除链接。正常关闭本轮空闲的 .NET 编译服务，清理 429 个可重建的中间文件和缓存。按文件长度合计从 604,315,279 降至 90,720,124 字节，减少 513,595,155 字节（489.80 MiB）。保留测试版、运行依赖、测试程序、脚本、日志和截图。
