# F9 专家模式勾选后实时改值 · 2026-12-26

基线为 `cdc7f4c` 加现有工作区改动，含[紧凑布局](compact-f9-1226.md)。在 Windows x64 上用 MSVC 2022、Qt 6 Widgets、CMake Ninja Release 和 GoogleTest。仅使用临时偏好、合成参数与工具组映射。

## 操作范围

勾选单值参数后，输入有效值即修改本次命令并更新预览。输入不完整的颜色或数值组时保留上次有效值。未勾选时先改值不改命令。重复路径单独追加，原有多条记录在「附加参数」内逐项修改。普通模式保留原有下拉选择和「添加参数」。

## 复现

在仓库根目录执行[构建脚本](../../build_qa/live-args-1226/build.cmd)和[测试脚本](../../build_qa/live-args-1226/test.ps1)，使用[专项测试目标](../../build_qa/live-args-1226/focus.cmake)。以下命令为重测使用新的日志名称。

```powershell
$d='build_qa/live-args-1226'
& "$d/build.cmd" gams gams_ui_tests
$env:QT_STYLE_OVERRIDE='Fusion'
& "$d/test.ps1" repeat 'CompileOptions.ExpertChecks*:CompileOptions.*Picker*:CompileOptions.ExpertCommandRowsEditInsertRemoveAndRestore:CompileOptions.FullParameterListsKeepStageAndFamilyFlagsSeparate:CompileOptions.CompatibleCarveHullPreservesExpertArgumentsAndProfile:EditorLayoutTest.CompilerManualMatchesParameterPickerForEveryStage:EditorLayoutTest.LanguageCompilerHelpAndStatusMessagesUseTheSelectedLanguage:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp'
& "$d/test.ps1" repeat150 'CompileOptions.ExpertChecks*' 1.5
```

## 实测

[构建完成](../../build_qa/live-args-1226/verify-build.log)，保留[本轮测试版](../../build_qa/live-args-1226/gams.exe)。[专项测试 14/14 通过](../../build_qa/live-args-1226/verify.log)，[150% 缩放复测 3/3 通过](../../build_qa/live-args-1226/verify150.log)。[100% 截图](../../build_qa/live-args-1226/verify/expert-checks.png) · [150% 截图](../../build_qa/live-args-1226/verify150/expert-checks.png) · [测试明细](../../build_qa/live-args-1226/verify.xml)

- Qt 模拟点击勾选 `-brushunion`，连续键入 `0.25` 后直接检查附加参数和命令预览。未点击更新按钮，取消勾选再改值时没有写入。手输其他参数里的引号、空格和变量保持不变。
- 线程数连续输入 16，再单步减到 15。切换下拉选项后验证命令。在文件名中间插入空格和文字，检查光标位置和自动引号。切换到 RAD 改反弹次数为 0，再回到 CSG 仍显示 15。保存前偏好不变，保存后核对两个阶段的完整文本。
- 颜色只填两个数、四元组只填三个数或路径缺少引号时，不替换已有有效值。检查重复 WAD 路径只在明确追加时写入。普通模式、方案切换、取消、手册对照与语言资源检查通过。

## 未验证

没有运行实际地图、外部 GoldSrc 编译器、游戏或 HLDS，未运行全量回归、打包或发布。未估算性能变化。

## 清理

核对本轮新建的 `build_qa/live-args-1226` 清单及路径，排除链接和在用文件，移除 418 个可重建的中间文件和缓存。按文件长度从 600,561,311 降至 89,028,365 字节，实测减少 511,532,946 字节（487.84 MiB）。保留测试版、依赖、脚本、测试程序、截图和日志。
