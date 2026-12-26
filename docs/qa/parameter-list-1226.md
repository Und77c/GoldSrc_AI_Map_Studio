# F9 专家模式参数勾选 · 2026-12-26

基线为 `cdc7f4c` 加原工作区改动。Windows x64，MSVC 2022，Qt 6 Widgets，CMake Ninja Release，GoogleTest。使用临时偏好、合成参数与工具组映射。只构建本地[测试版](../../build_qa/parameter-list-1226/gams.exe)和专项测试。

## 复现

在仓库根目录执行。使用[构建脚本](../../build_qa/parameter-list-1226/build.cmd)、[测试目标设置](../../build_qa/parameter-list-1226/focus.cmake)和[测试脚本](../../build_qa/parameter-list-1226/test.ps1)。以下命令使用新的运行名，保留原始证据。

```powershell
$d='build_qa/parameter-list-1226'
& "$d/build.cmd" gams gams_ui_tests
& "$d/test.ps1" repeat 'CompileOptions.ExpertChecks*:CompileOptions.*Picker*:CompileOptions.ExpertCommandRowsEditInsertRemoveAndRestore:CompileOptions.FullParameterListsKeepStageAndFamilyFlagsSeparate:CompileOptions.CompatibleCarveHullPreservesExpertArgumentsAndProfile:EditorLayoutTest.CompilerManualMatchesParameterPickerForEveryStage:EditorLayoutTest.LanguageCompilerHelpAndStatusMessagesUseTheSelectedLanguage:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp'
$env:QT_STYLE_OVERRIDE='Fusion'
& "$d/test.ps1" repeatDark 'CompileOptions.ExpertChecks*'
& "$d/test.ps1" repeatDark150 'CompileOptions.ExpertChecks*' 1.5
```

## 实测

- [构建成功](../../build_qa/parameter-list-1226/final-build.log)。[专项测试](../../build_qa/parameter-list-1226/final.log)通过 13/13 项，见 [GoogleTest 明细](../../build_qa/parameter-list-1226/final.xml)。包括普通模式、工具组切换、阶段重排、附加参数保存、语言资源和五种语言的参数表。
- Qt 模拟鼠标点击名称后只更新说明。勾选 `-noclip` 和 `-brushunion` 后，把阈值从 0.1 更新为 0.25，命令预览同步。手输大写参数能回显。取消勾选后保留其他参数的双引号、空格、变量和地图输入。切换 VIS 快速和完整模式时只选中其中一个，取消后恢复正常。RAD 的 `-lights` 只显示说明。滚动后能点击末项，切换内置方案清除旧勾选，取消窗口不写入附加参数。
- 空路径、缺少右引号和重复 WAD 路径受到保护。有多条同名路径时，须在附加参数里单独修改。负坐标的四值参数可完整移除。
- Windows 默认样式下记录了[浅色界面](../../build_qa/parameter-list-1226/final/expert-checks.png)。按程序深色模式使用 Fusion 重测新增交互，[100% 通过 2/2](../../build_qa/parameter-list-1226/fusion.log)，[150% 通过 2/2](../../build_qa/parameter-list-1226/fusion150.log)。[CSG 截图](../../build_qa/parameter-list-1226/fusion/expert-checks.png) · [RAD 截图](../../build_qa/parameter-list-1226/fusion/expert-rad.png) · [150% CSG](../../build_qa/parameter-list-1226/fusion150/expert-checks.png) · [150% RAD](../../build_qa/parameter-list-1226/fusion150/expert-rad.png)。

## 未验证

未运行全量回归，未使用实际地图、GoldSrc 编译器、游戏或 HLDS，未打包发布。截图为对话框客户区，未逐一检查所有语言和屏幕尺寸下的排版。未估算性能效果。

## 清理

仅清理本轮新建的 `build_qa/parameter-list-1226` 内的中间文件。按文件清单移除 429 个对象、静态库、已嵌入的着色器副本和生成缓存等。确认本轮启动的 .NET 编译服务空闲并正常关闭后，移除其占用的 11 个缓存文件，已计入总数。按文件字节统计从 603,718,891 降至 90,126,688，减少 513,592,203 字节（489.80 MiB）。保留测试版、依赖、脚本、测试程序、日志、XML 和截图。
