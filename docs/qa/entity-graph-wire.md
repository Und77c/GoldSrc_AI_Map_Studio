# 实体关联图拖线专项验证 · 2026-12-22

在「地图 → 实体关联图…」点「加入画布…」找到地图里已有的门。按住按钮卡片右侧的金色实点，拖到门卡片左侧的蓝色空心点。下图为松手前的合成测试截图。

![从按钮拖向门](entity-graph-wire-drag.png)

松开后，未命名的门获得 `door_1`，按钮的 `target` 同步写入。双击连线将延迟改为 1.25 秒。右键连线可以断开。图中的时间是字段值，未测量游戏内开门时间。

![连线与延迟](entity-graph-wire-connected.png)

## 实测

工作区基于 `3c8c9b9`，保留既有 AGENTS.md 修改、未提交的关联图、[浏览记录](entity-graph.md)和[属性记录](entity-graph-edit.md)。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用项目合成房间、内存中创建的实体及测试 FGD。[测试版（已清理）](refine-1224.md#archive-entity-graph-wire) SHA256 为 `BF8C57FBC7E892E45F7F72A80D93920685DC79B6D5A97F7E8B7BED33C39E683F`。

| Qt 缩放 | 结果 | 总用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 7/7 通过 | 4.796 秒 | [日志](../../build_qa/entity-graph-wire/tests.log) · [XML](../../build_qa/entity-graph-wire/tests.xml) · [多条输出](../../build_qa/entity-graph-wire/entity-graph.png) |
| 150% | 7/7 通过 | 4.748 秒 | [日志](../../build_qa/entity-graph-wire/scale150/tests.log) · [XML](../../build_qa/entity-graph-wire/scale150/tests.xml) · [拖动](../../build_qa/entity-graph-wire/scale150/drag.png) · [连线](../../build_qa/entity-graph-wire/scale150/connected.png) |

新增三项 GoogleTest。通过 Qt 发送鼠标、菜单和快捷键事件，核对草稿字段、修订号和原始字节。

- `EntityGraphDragsButtonToDoorChangesDelayDisconnectsAndRedoes` 检查搜索、反向拒绝、正向拖线、自动命名、一次撤销两字段、Ctrl+Y、负延迟拒绝、正常延迟、断开后保留门名和延迟、撤销后新操作清除重做以及过期草稿保护。
- `EntityGraphEditsOnlyChosenTimedPairAndProtectsSharedTargets` 检查输入侧线条汇合处的鼠标状态、修改 `lamp#1` 保留另一条 `lamp` 输出、同名多目标断开前取消及撤销恢复。
- `EntityGraphAddsTimedOutputOnLaterPageAndRefusesToOverwriteTarget` 检查多选加入、拒绝覆盖已有普通目标、定时输出自动翻页、单独修改和移除以及逐步撤销。
- 另四项覆盖同一窗口的搜索、翻页、属性编辑、历史返回、定位和自定义 FGD。

初次检查发现拖线时会残留上次的失败提示，现已在开始拖线时重置。最终截图核对了中文拖动预览和连线。脚本检查英文、俄文、日文、韩文 JSON 中关联图与菜单的 39 个界面键，每个键都有唯一非空译文，且占位符一致。部署工具仍提示缺少 Qt 自带的 translations/catalogs.json，应用译文使用内嵌 JSON。

## 复现

沿用[关联图构建环境和配置命令](entity-graph.md#复现)，将 `$b` 改为新的 `build_qa/entity-graph-wire-repeat`。本轮保留[配置](../../build_qa/entity-graph-wire/config.log)、[首次构建](../../build_qa/entity-graph-wire/build.log)、[中间构建](../../build_qa/entity-graph-wire/check.log)及[最终构建](../../build_qa/entity-graph-wire/checked.log)。从项目根目录运行以下命令。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 范围

拖线沿用 Ctrl+K 支持的配对。普通延迟作用于发送方，定时管理器按输出单独保存。画布上的操作仅更新当前草稿，写盘仍需保存。未估算性能收益。未验证真实地图、游戏运行时、所有模组类型或其他语言的布局。未启动游戏或 HLDS，未运行完整回归，未打包或发布。

## 清理

保存测试版、依赖、测试程序、日志及截图。按[清单](../../build_qa/entity-graph-wire/cleanup.csv)核对路径、链接及占用后，逐个删除本轮生成的 459 个中间文件和缓存，按文件长度共 587,284,683 字节（560.08 MiB），复查残留 0 个。编译服务仍在运行，暂留 `build_qa/entity-graph-wire/tmp/VBCSCompiler` 下 11 个缓存文件，共 2,242,352 字节。
