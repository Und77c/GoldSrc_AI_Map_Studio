# 对象属性中的 FGD 参数说明 · 2026-12-25

基于 `cdc7f4c` 及工作区原有未提交改动。Windows x64、MSVC 2022、Qt 6 Widgets、CMake Ninja Release 和 GoogleTest。使用内置中英文 FGD、临时定义及合成房间。没有读写真实地图、启动游戏、运行全量回归或打包发布。

## 实测

- [解析测试](../../build_qa/field-help-1225/verified-unit.log) 3/3 通过。覆盖默认值之后的说明、字符串拼接、缺省和空串、继承、译文覆盖及原文回退。
- [界面测试](../../build_qa/field-help-1225/final.log) 6/6 通过。合成房间中选取一个固体创建 `func_illusionary`。点击 `renderfx` 后，列表下方显示「选择闪烁、脉冲等附加显示效果」和当前选项。键、值、下拉框的悬停提示均不含选项列表。点击「帮助」后可滚动查看选项，窗口大小不变。再次打开下拉框显示简短说明，值从 0 改到 2 后显示「快速脉动」，取消后草稿版本未变。另核对中英文灯光、门的旧空串、来源切换、切换类及自定义键。[100% 截图](../../build_qa/field-help-1225/final/renderfx.png) · [自定义字段](../../build_qa/field-help-1225/final/field-source.png) · [未选中时](../../build_qa/field-help-1225/final/light-chinese-fgd.png)
- 同一渲染特效用例在 150% 缩放下 [复测通过](../../build_qa/field-help-1225/scale150.log)。[150% 截图](../../build_qa/field-help-1225/scale150/renderfx.png)中说明仍占两行。
- 未验证其他缩放、多屏切换及所有第三方 FGD。四份界面译文 JSON 均可解析，未逐语言检查显示。无性能估算。

## 复现

从仓库根目录使用 PowerShell。[构建脚本](../../build_qa/field-help-1225/build.cmd)和[测试目标设置](../../build_qa/field-help-1225/focus.cmake)仅适用于本机 QA 环境。[构建记录](../../build_qa/field-help-1225/verified-build.log) · [界面测试脚本](../../build_qa/field-help-1225/test.ps1)

```powershell
$d='build_qa/field-help-1225'
New-Item -ItemType Directory -Force "$d/tmp" | Out-Null
& "$d/build.cmd" gams gams_ui_tests gams_tests
$env:PATH="$pwd\.deps\bin;$env:PATH"
$env:TEMP="$pwd\$d\tmp"
$env:TMP=$env:TEMP
& "$d/gams_tests.exe" '--gtest_filter=Fgd.InheritedFieldKeepsAuthorHelpSeparateFromDefaultsAndOptions:Fgd.FieldSourceSurvivesSameNamedBaseAndCaptionTranslation:Fgd.ConcatenationRequiresAnotherValueAndKeepsExplicitEmptyDefaults'
& "$d/test.ps1" final 'EditorLayoutTest.RenderFxClickExplainsOnlyCurrentChoiceBelowTable:EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap:EditorLayoutTest.FuncGroupShowsSourceForSelectedPropertyAndCustomKeys:EditorLayoutTest.ChineseLightDisplaysTranslatedFieldsAndKeepsMapValues:EditorLayoutTest.SparseLightShowsEveryFgdFieldInBothModes:EditorLayoutTest.SlidingDoorChoicesShowZeroDefaultsAndPreserveLegacyValues'
& "$d/test.ps1" scale150 'EditorLayoutTest.RenderFxClickExplainsOnlyCurrentChoiceBelowTable' 1.5
```

## 清理

按[本轮文件清单](../../build_qa/field-help-1225/cleanup.csv)核验并移除 436 个编译中间文件、缓存和重复截图，文件长度合计 506,644,030 字节（483.17 MiB）。关闭本次构建启动的空闲 VB/C# 编译器服务后，已清除占用中的临时分析器。保留[测试版](../../build_qa/field-help-1225/gams.exe)、运行依赖、专项测试程序、复现脚本、最终日志和截图。文件大小按清理前实际长度计算，未测量磁盘分配块。
