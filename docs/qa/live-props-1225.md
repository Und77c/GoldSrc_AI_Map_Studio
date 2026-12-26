# 地图实体属性跟随选择 · 2026-12-25

## 范围

对地图中单选的实体，Alt+Enter 打开可常驻的「对象属性」。从属性窗口回到地图或切换实体时，先校验原实体的改动，再将有效修改作为一条记录应用到当前草稿。没有编辑时不会添加撤销记录。Ctrl+Z 在地图或属性窗口中可撤销已应用的修改。文本框正在输入时保留自身的撤销行为。点空白处后窗口保留，下一次选择实体时继续显示。

## 实测环境和复现

基线为 `cdc7f4c` 和原有工作区改动。Windows x64、MSVC 2022、Qt 6 Widgets、CMake Ninja Release、GoogleTest。仅使用合成实体、测试房间和测试用 FGD。测试版位于 [gams.exe](../../build_qa/live-props-1225/gams.exe)。[构建脚本](../../build_qa/live-props-1225/build.cmd) 使用独立目录，[测试源列表](../../build_qa/live-props-1225/focus.cmake) 限定六个集成测试文件。[测试脚本](../../build_qa/live-props-1225/test.ps1) 设置 Windows 平台和界面缩放，保留日志、XML 和截图。

在项目根目录用 PowerShell 运行以下命令。

```powershell
$d='build_qa/live-props-1225'
& "$d/build.cmd" gams gams_ui_tests
& "$d/test.ps1" verified 'EditorLayoutTest.FloatingProperties*:EditorLayoutTest.ObjectHelpShowsWholeEntityWithoutSelectionAndFollowsStagedClass:EditorLayoutTest.RenderFxClickExplainsOnlyCurrentChoiceBelowTable:EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap:EditorLayoutTest.FuncGroupShowsSourceForSelectedPropertyAndCustomKeys:EditorLayoutTest.FgdPropertiesFollowClassAndCommitOnlyEditedValues:EditorLayoutTest.ObjectPropertiesShowsCompactOriginAndKeepsExactValue:EditorLayoutTest.ObjectPropertiesStagesYawFlagsAndVisibility:Desktop.HLToolsClearedRecipeValueInheritsWhileExplicitZeroSurvives:DoorPreview.LiveTypingChangesGridAndCameraBeforeCommitAndCancelsCleanly:EditorLayoutTest.ExternalClosePromptsAbovePropertiesAndRestoresStagedValueOnCancel:EditorLayoutTest.ObjectPropertiesPaletteStagesRenderColorAndKeepsRawRgbEditable:EditorLayoutTest.SlidingDoorChoicesShowZeroDefaultsAndPreserveLegacyValues:MapAssistant.EditorRepairWaitsForSelectionAndCorrectSavedValueAndTracksUndo:MapAssistant.EditorRepairRequiresUniqueTargetAndDoesNotApproveUnrelatedEdits:BrushOwnership.ContextMenuBindsSelectionAndDetachesItWithOneUndo:BeginnerGuide.RealControlsAdvanceFromTheWelcomeCardToBuildSettings:MapAssistant.EditorRepairAddsMissingOriginBeforeEstimatingClearance:EditorLayoutTest.ObjectPropertiesLightPalettePreservesBrightnessAndUndo:EditorLayoutTest.OpeningPlayerPropertiesKeepsMissingAnglesImplicit:EditorLayoutTest.SkyBrowserChecksFacesBeforeStagingWorldName'
& "$d/test.ps1" verified150 'EditorLayoutTest.FloatingProperties*' 1.5
$env:QT_SCALE_FACTOR='1'
$env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$d\repeat"
& "$d/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.FloatingProperties*:EditorLayoutTest.ObjectPropertiesStagesYawFlagsAndVisibility' '--gtest_repeat=8' '--gtest_fail_fast'
$env:QT_QPA_PLATFORM='offscreen'
& "$d/gams_ui_tests.exe" '--gtest_filter=SelectionMenu.CutAndPastePointFromMenuThenOpenItsProperties'
```

## 最终实测

- [构建](../../build_qa/live-props-1225/rapid-build.log) 完成。[100% 缩放](../../build_qa/live-props-1225/verified.log) 通过 22/22，[150% 缩放](../../build_qa/live-props-1225/verified150.log) 通过 2/2。[重复验证](../../build_qa/live-props-1225/rapid.log) 连续 8 轮各通过 3/3，[离屏菜单用例](../../build_qa/live-props-1225/menu.log) 通过 1/1。重复项单列。
- 在俯视图用鼠标选中灯光 A，改亮度和名字，文本未按回车即点 B。窗口切到 B，B 的名字保持原值，草稿仅增加一次修订。窗口内按 Ctrl+Z 后地图字节与修改前一致，仍选中 B。重做、点空白、再选实体后仍只有一个窗口。[100% 截图](../../build_qa/live-props-1225/verified/entity-b.png) · [150% 截图](../../build_qa/live-props-1225/verified150/entity-b.png)
- 将门实体的 spawnflags 填成 bad 时保留输入并阻止切换。修正成 64 后切换成功，在地图中撤销后表格和草稿同步恢复。还检查了焦点、帮助、FGD 默认值、门预览、颜色、关闭提示和相关引导步骤。

## 排查记录

[首轮](../../build_qa/live-props-1225/probe.log) 通过 7/10。帮助窗口关闭后仍被引用，快速重开属性时发生访问异常。[单测角度](../../build_qa/live-props-1225/yaw.log) 重现异常，[单测门预览](../../build_qa/live-props-1225/door.log) 通过。[初次修复](../../build_qa/live-props-1225/focus.log) 通过 2/2。[扩大专项范围](../../build_qa/live-props-1225/selection.log) 通过 17/18，手动确定时保留选择影响了引导步骤。将保留选择限定在自动应用、撤销和重做后，[首次 22 项](../../build_qa/live-props-1225/final.log) 全通过。

[首次重复运行](../../build_qa/live-props-1225/repeat.log) 没有预建截图目录，补建后[再次运行](../../build_qa/live-props-1225/rechecked.log) 仍遇到角度测试访问异常，已终止该次测试进程。窗口现在只响应本次打开后实际获得焦点再返回地图的通知。测试等待窗口激活，检查标签页仍有效，并自动创建截图目录。修复后按上表复测通过。

## 未验证

未在真实地图、多显示器、长时间连续编辑、三维视口手动点选或游戏中验证。未做全量回归、性能测量、打包或发布。

## 清理

已根据[本轮文件清单](../../build_qa/live-props-1225/cleanup.csv)核对绝对路径和重解析点，删除本次编译中间文件、缓存、重复截图和临时合成样例。复查 503 个文件均已删除，按实测文件长度合计 525,511,256 字节，约 501.17 MiB。保留当前测试版、依赖、测试程序、脚本、日志和最终截图。
