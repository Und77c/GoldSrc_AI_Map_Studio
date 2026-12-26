# F9 按版本识别混合编译参数 · 2026-12-26

## 实测环境

基线 cdc7f4c，开工时工作区已有 88 个跟踪文件改动、34 个未跟踪项，无暂存。保留原有修改。在独立 build_qa/detect-args-1226 构建 [Windows x64 测试版](../../build_qa/detect-args-1226/gams.exe)。使用 MSVC 2022、C++20、Qt 6.8.1、CMake Ninja Release、GoogleTest 1.15.2，Windows 平台插件和 Fusion 样式。仅使用合成输入。测试使用临时设置及模拟程序的独立副本，测试版目录没有真实编译工具组。

## 复现

从项目根目录执行。保留[构建脚本](../../build_qa/detect-args-1226/build.cmd)、[测试目标裁剪配置](../../build_qa/detect-args-1226/focus.cmake)和[测试脚本](../../build_qa/detect-args-1226/test.ps1)。配置只将桌面测试目标的源码缩减为 desktop、map_editor 和 editor_layout，执行时再按用例过滤。

~~~powershell
$d = 'build_qa/detect-args-1226'
& "$d/build.cmd" gams_mock_csg gams gams_ui_tests
$env:QT_STYLE_OVERRIDE = 'Fusion'
& "$d/test.ps1" final 'CompileOptions.Detects*:CompileOptions.ExpertChecks*:CompileOptions.*Picker*:CompileOptions.ExpertCommandRowsEditInsertRemoveAndRestore:CompileOptions.FullParameterListsKeepStageAndFamilyFlagsSeparate:EditorLayoutTest.CompilerManualMatchesParameterPickerForEveryStage:EditorLayoutTest.LanguageCompilerHelpAndStatusMessagesUseTheSelectedLanguage:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp'
& "$d/test.ps1" final150 'CompileOptions.Detects*' 1.5
~~~

## 实测结果

- [构建日志](../../build_qa/detect-args-1226/final-build.log)。100% 缩放下 16/16 通过，用时 3485 ms。[日志](../../build_qa/detect-args-1226/final.log) · [XML](../../build_qa/detect-args-1226/final.xml) · [专家模式截图](../../build_qa/detect-args-1226/final/mixed-tools.png)
- 150% 缩放下重跑新增 3 项，3/3 通过，用时 1534 ms。[日志](../../build_qa/detect-args-1226/final150.log) · [XML](../../build_qa/detect-args-1226/final150.xml) · [截图](../../build_qa/detect-args-1226/final150/mixed-tools.png)。两张混搭截图中，BSP 数值、附加参数与命令预览均为 640，版本号和底部操作可见。
- 从编辑器设置打开选项，模拟 CSG 用 SDHLT v1.2.0、BSP 用 VHLT v3.4 VL34、VIS 用 ZHLT v3.4 Final、RAD 用统一版 HLTools v1.0.0。单独指定 VIS 程序优先于无效目录。识别同一行的 -low 和 -high、用法中的方括号、未知新开关和原文说明。帮助例句中的 -obsolete 不入表，明确拒绝的 -full 被过滤。重排命令后参数仍归原阶段，取消不保存。
- 同一路径的模拟 VHLT 帮助从 VL34 换到 VL35 后，连续刷新不保留旧选项。参数个数不一致时只读。新数值参数可勾选、改值并移除。版本标识与工具组不符时保留原手填文本，仍可编辑。模拟 HLTools VIS 分别声明 -maxdistance 不可用与可用，验证说明项和数值框切换。
- 另查编辑现有参数、无效输入、重复路径、普通模式和专家模式同步、五语手册与内置参考及翻译资源。

## 清理

先保留报告及证据，核对项目路径和重解析点，按清单逐个检查占用后清理 418 个本轮生成的对象文件、静态库、着色器中间文件、发布中转副本与缓存。按文件长度合计，目录从 603,309,370 降至 89,703,263 字节，实测释放 513,606,107 字节（489.81 MiB）。保留测试版、运行依赖、模拟程序、验证脚本、日志、XML 和截图。清理后复核报告中的 11 个文件链接。

## 未验证范围

未运行真实编译器、真实地图编译、游戏或 HLDS，未测试 x86，未执行回归、打包或发布。帮助格式未覆盖所有第三方分支。列表依据当前程序的版本和帮助，沿用已有检测器对部分开关的试探。未逐项验证全部参数组合，编译时仍需原有整条命令检查。未估算真实性能收益。
