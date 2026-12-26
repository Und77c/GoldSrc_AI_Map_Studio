# 视图工具栏移除「辅助固体」 · 2026-12-26

## 改动

移除「实体名」和「全图」之间的「辅助固体」下拉按钮。ND、HI、CL、TR 依然分别控制 NODRAW/NULL、HINT、CLIP、TRIGGER。命令栏和 F8「显示筛选」共用四个动作，沿用原来的显示偏好设置。没有改动地图文件或固体内容。

## 条件和命令

基线为 `cdc7f4c` 和用户工作区既有改动。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、CMake Ninja Release、GoogleTest。独立目录使用[构建脚本](../../build_qa/view-toolbar-1226/build.cmd)、[源文件列表](../../build_qa/view-toolbar-1226/focus.cmake)和[测试脚本](../../build_qa/view-toolbar-1226/test.ps1)。测试使用空白草稿、合成房间与重合的 NULL、CLIP 固体。首次编译发现 F8 面板还引用已删除的菜单，出现 [C2065](../../build_qa/view-toolbar-1226/first-errors.log)。已在创建显示筛选面板时直接建立四个动作，归地图编辑器持有。

从项目根目录执行以下 PowerShell 命令。

```powershell
$d='build_qa/view-toolbar-1226'
& "$d/build.cmd" gams gams_ui_tests
undefined
Get-ChildItem resources/i18n -File -Filter '*.json' | ForEach-Object {
    $translation = Get-Content -LiteralPath $_.FullName -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable -ErrorAction Stop
    "$($_.Name) $($translation.Count)"
}
```

## 实测

- [最终构建](../../build_qa/view-toolbar-1226/toolbar-build.log)完成。[100% 缩放](../../build_qa/view-toolbar-1226/toolbar.log) 6/6 通过，[150% 缩放](../../build_qa/view-toolbar-1226/toolbar150.log) 复测 1/1 通过。截图可见实体名紧邻全图。[100% 截图](../../build_qa/view-toolbar-1226/toolbar/view-toolbar.png) · [150% 截图](../../build_qa/view-toolbar-1226/toolbar150/view-toolbar.png)
- 每个命令栏按钮都能切换相应复选框，再由复选框还原按钮状态。另验 F8 开关面板、工具栏布局、重开后的 CLIP 设置、隐藏 CLIP 后的显示和点选。显示切换没有改变合成地图字节和修订号。[四份语言文件](../../build_qa/view-toolbar-1226/translations.log)均能解析。
- 初次 150% 测试时，命令栏末尾的 ND 按钮未显示。[初测](../../build_qa/view-toolbar-1226/large.log)和[调整测试窗口宽度后](../../build_qa/view-toolbar-1226/final150.log)都未通过可见性断言。最终只在测试中按命令栏的推荐宽度预留空间，保留可见性与鼠标点击检查。程序窗口宽度和折叠行为未改动。

## 未验证

未检查窄窗口折叠菜单中的操作、其他分辨率和真实地图。未运行全量回归、游戏或发布打包。[当前测试版](../../build_qa/view-toolbar-1226/gams.exe)

## 清理

按[本轮清单](../../build_qa/view-toolbar-1226/cleanup.csv)核对路径、重解析点和长度，清理中间文件、缓存及重复截图。已核实删除 426 个文件，按文件长度合计 525,126,214 字节，约 500.80 MiB。保留测试版、依赖、脚本、日志及最终截图。
