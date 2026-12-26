# 地图快捷键设置 · 2026-12-26

## 范围

从「工具 → 快捷键设置…」或 F2「快捷键」进入。支持按命令、默认键或当前键查找，输入一组按键、清除、单项恢复或整页恢复。确认或应用后更新已打开的地图，新地图读取相同偏好。保留默认 Ctrl+3 和 Ctrl+4 与同号分组的优先规则。F5 行走按键仍在「3D视图」配置。手册、教程和部分操作提示保留默认键位。

## 条件及复现

基线 `cdc7f4c` 加现有工作区改动。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、CMake Ninja Release、GoogleTest。使用独立偏好目录、空白地图、合成方块与测试房间。使用[构建脚本](../../build_qa/shortcuts-1226/build.cmd)、[专项源文件配置](../../build_qa/shortcuts-1226/focus.cmake)、[测试脚本](../../build_qa/shortcuts-1226/test.ps1)。从仓库根目录执行以下 PowerShell 命令。

```powershell
$d='build_qa/shortcuts-1226'
& "$d/build.cmd" gams gams_ui_tests
& "$d/test.ps1" verify 'EditorShortcuts.*:Desktop.ConfigurationPagesAndApplyCancel:Desktop.JackShortcutsConfigureShowAndExportMessages:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.GridSizeAndDisplayChoicesSurviveReopening'
& "$d/test.ps1" verify150 'EditorShortcuts.*' 1.5
```

## 实测结果

[构建完成](../../build_qa/shortcuts-1226/verify-build.log)，保留[测试版](../../build_qa/shortcuts-1226/gams.exe)。[100% 缩放](../../build_qa/shortcuts-1226/verify.log)通过 9/9 项，[150% 缩放](../../build_qa/shortcuts-1226/verify150.log)重测新增的 4/4 项通过。此构建记录了 [67 个可调整的命令](../../build_qa/shortcuts-1226/verify.xml)。[100% 截图](../../build_qa/shortcuts-1226/verify/shortcuts.png) · [150% 截图](../../build_qa/shortcuts-1226/verify150/shortcuts.png)

- 三维居中从 Ctrl+3 改为 F。应用前原键有效，应用后从二维视口发送原键未触发居中，F 触发一次，三维视图画面变化，地图原始字节保持不变。取消后保留上次已应用的值。其他窗口与重新创建的窗口均读取新绑定。
- 用 Ctrl+Alt+J 验证同一工作区两张地图。初次[多地图测试](../../build_qa/shortcuts-1226/multi.log)有一次视口焦点检查失败。测试改按各自的地图子窗口查找顶视图，[复测通过](../../build_qa/shortcuts-1226/workspace.log)，每个活动地图的居中命令均触发一次。
- 检查与现有命令、编号组、固定控制键冲突时阻止应用。验证清除、重开后仍未绑定、单项和全部恢复、无匹配搜索、腾出 Shift+B 给其他命令，以及原有视口快捷键作用范围。检查配置页、面板、网格、语言词条与手册资源。

## 未验证

未在真实地图或游戏内测试，未逐一按下全部 67 个命令，未验证所有键盘布局、系统全局热键和其他软件抢占按键的情形。没有运行全量回归、打包或发布。

## 清理

已按[本轮清单](../../build_qa/shortcuts-1226/cleanup.csv)核对绝对路径、重解析点和文件长度。复查确认删除 429 个中间文件、临时缓存及重复截图，文件长度合计 507,859,085 字节，约 484.33 MiB。保留测试版、依赖、脚本、测试日志和最终截图。
