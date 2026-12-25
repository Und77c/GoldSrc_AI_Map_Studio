# 实体关联图中的参数修改 · 2026-12-22

在「地图 → 实体关联图…」单击两侧实体可继续追踪。双击任意实际实体可编辑它的参数。右键菜单提供「属性…」和「在地图中定位」。点「确定」提交到当前草稿，关闭关联图后仍需按平时的方式保存地图。

![实体关联图与撤销按钮](entity-graph-edit.png)

## 实测

基于 `3ba57c9` 和上轮未提交的关联图，保留已有 AGENTS.md 修改和[上轮记录](entity-graph.md)。使用 Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2，仅测试固定合成房间和临时实体、FGD。[测试版（已清理）](refine-1224.md#archive-entity-graph-edit) SHA256 为 `D15588E8852173456C55FD5333B7AE370FEB3A484215FE142ABB5A6BD2A3950D`。

| Qt 缩放 | 结果 | 测试耗时 | 证据 |
| --- | --- | --- | --- |
| 100% | 4/4 通过 | 3.040 秒 | [日志](../../build_qa/entity-graph-edit/tests.log) · [XML](../../build_qa/entity-graph-edit/tests.xml) · [对象属性](../../build_qa/entity-graph-edit/properties.png) · [刷新后](../../build_qa/entity-graph-edit/after-edit.png) |
| 150% | 4/4 通过 | 3.021 秒 | [日志](../../build_qa/entity-graph-edit/scale150/tests.log) · [XML](../../build_qa/entity-graph-edit/scale150/tests.xml) · [对象属性](../../build_qa/entity-graph-edit/scale150/properties.png) · [刷新后](../../build_qa/entity-graph-edit/scale150/after-edit.png) |

新增 `EntityGraphEditsCardRefreshesLinksAndUndoesOnlyDialogChanges`。用 Qt Test 发送单击、双击、快捷键和上下文菜单事件。双击右侧灯，将 `targetname` 从 `lamp` 改到 `new_lamp`，确认中间仍为原中继，搜索列表含新名称，指向旧名称的连线变红。Ctrl+Z 恢复名称、连线和草稿原始字节。多按一次没有撤销打开窗口前的操作。还验证了取消、连续两次修改后逐步撤销、右键修改左侧中继和定位到它。检查两种缩放下的中文属性和刷新截图。

其他三项关联图专项覆盖定时输出、同名实体、搜索、翻页、孤立和动态目标、自定义 FGD、快照过期后的定位保护。仅核对英文、日文、韩文和俄文 JSON 中图内及入口的 22 个界面键各有一条非空译文，且占位符一致。Qt 部署工具仍提示缺少 Qt 自带的 translations/catalogs.json，应用译文使用内嵌 JSON。

## 复现

沿用[上轮构建命令](entity-graph.md#复现)，将 `$b` 改为新的 `build_qa/entity-graph-edit-repeat`。[配置](../../build_qa/entity-graph-edit/config.log)、[首次编译](../../build_qa/entity-graph-edit/build.log)后，修改翻页和局部变量名并再次[构建](../../build_qa/entity-graph-edit/checked.log)。两轮缩放均在最终构建上运行。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 边界

图内撤销限本次打开后确认的字段修改，遵循草稿的撤销容量。改名不会代替用户改写其他实体的引用。缺失或动态目标本身没有可编辑的实体。未估算性能收益，未验证真实地图、游戏运行时或其他语言的布局，未运行完整回归，未启动游戏或 HLDS，未打包或发布。

## 清理

保存测试程序、依赖、日志和截图。按[清单](../../build_qa/entity-graph-edit/cleanup.csv)核对路径、链接和文件占用，逐个删除本轮生成的 458 个中间文件与缓存，按文件长度合计 585,530,966 字节（558.41 MiB），复查残留 0 个。编译服务仍在运行，暂留 `build_qa/entity-graph-edit/tmp/VBCSCompiler` 下 11 个缓存文件，共 2,242,352 字节。
