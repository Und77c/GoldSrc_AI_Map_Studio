# 对象属性中的实体说明 · 2026-12-25

## 问题

在 `PropertyForm::exec` 中，「帮助」以前只查询当前行。未选择参数或参数没有 FGD 定义时，只能看到编辑方式。现在可直接打开当前类的说明，保留属性列表下方的简短说明。帮助窗口使用正在编辑的类名和字段列表，不写入草稿。

## 测试条件和命令

基线为 `cdc7f4c` 加工作区原有未提交改动。Windows x64、MSVC 2022、Qt 6 Widgets、CMake Ninja Release、GoogleTest。仅使用合成房间、内置中文版 Counter-Strike FGD 和临时 FGD。首次编译时 `editor_layout.cpp` 超出 MSVC 普通对象文件的节数限制，见 [C1128 记录](../../build_qa/entity-help-1225/before.log)。对此测试文件启用 `/bigobj`。[构建脚本](../../build_qa/entity-help-1225/build.cmd) · [测试源文件列表](../../build_qa/entity-help-1225/focus.cmake) · [界面测试脚本](../../build_qa/entity-help-1225/test.ps1)

从仓库根目录运行以下 PowerShell 命令。

```powershell
$d='build_qa/entity-help-1225'
New-Item -ItemType Directory -Force "$d/tmp" | Out-Null
& "$d/build.cmd" gams gams_ui_tests
$filter='EditorLayoutTest.ObjectHelpShowsWholeEntityWithoutSelectionAndFollowsStagedClass:EditorLayoutTest.RenderFxClickExplainsOnlyCurrentChoiceBelowTable:EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap'
& "$d/test.ps1" final $filter
& "$d/test.ps1" scale150 $filter 1.5
```

## 实测

[测试版](../../build_qa/entity-help-1225/gams.exe)构建成功。[100% 缩放](../../build_qa/entity-help-1225/final.log)和 [150% 缩放](../../build_qa/entity-help-1225/scale150.log)均为 3/3 通过。

- 没选属性时直接点击「帮助」，[出生点说明](../../build_qa/entity-help-1225/final/player-help.png)显示类名、用途、放置建议、继承字段和选项。切换到 [cycler_sprite](../../build_qa/entity-help-1225/final/sprite-help.png) 后内容随之更新。输入「快速脉动」会选中匹配文字。按 Esc 关闭说明后仍能操作属性窗口，再次点帮助复用同一窗口，取消属性编辑不改变类名或草稿版本。[150% 截图](../../build_qa/entity-help-1225/scale150/player-help.png)
- 选中「渲染特效」后打开帮助，[定位到 renderfx](../../build_qa/entity-help-1225/final/effect-help.png) 并显示所有选项，属性表下方的简述与窗口大小保持不变。下拉框及键值单元格的悬停提示不列举选项。
- 自定义 FGD 中继承的说明 `Use <watts> here.` 原样显示，同一窗口也能看到另一个字段的选项。打开说明后再切换属性、智能显示和实体类，字段来源及简述仍正确。

## 未验证

未逐一核对其他游戏、第三方模组、所有界面语言或多显示器。没有性能估算。未运行全量回归，未操作真实地图、游戏或服务器，未打包和发布。

## 清理

按[清单](../../build_qa/entity-help-1225/cleanup.csv)核对后清除本轮 421 个编译中间文件和缓存，文件长度合计 502,895,738 字节（479.60 MiB）。保留测试版及依赖、专项测试程序、复现脚本、[最终构建日志](../../build_qa/entity-help-1225/final-build.log)、失败摘要、测试结果与截图。未测文件系统分配块。
