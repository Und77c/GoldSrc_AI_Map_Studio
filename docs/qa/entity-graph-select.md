# 实体关联图框选与批量删除专项验证 · 2026-12-22

在「地图 → 实体关联图…」的空白处按住左键拖动，选框碰到卡片即选中。Shift 追加，Ctrl 切换框内实体的选中状态，Esc 恢复框选前的选择。单击空白处清空选区。松开修饰键后拖动选中的卡片即可整组移动，也可按 Ctrl+C、Ctrl+V 复制粘贴。

![缩放平移后框选，灯出现两次只计一次，缺失目标跳过](entity-graph-select-drag.png)

按 Delete 或右键已选卡片，先核对待删清单。图中要删除一个中继和一扇门，组内连接只计算一次。由于还有同名的接收方，其他实体的引用会保留。默认保留门的固体，按回车取消。确认后 Ctrl+Z 一次恢复整组。

![删除清单及默认保留固体选项](entity-graph-select-delete.png)

## 实测

基于 `3c8c9b9` 和已有未提交改动，保留用户文件及先前的关联图功能。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。仅用合成房间、内存草稿及测试 FGD。[测试版（已清理）](refine-1224.md#archive-entity-graph-select) SHA256 为 `66ADC08C772169C9CCBE22DDDA23E9FEB53B60923BAA5AD8C1F9865191B8F299`。

| Qt 缩放 | 通过 | 用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 31/31 | 12.503 秒 | [日志](../../build_qa/entity-graph-select/tests.log) · [XML](../../build_qa/entity-graph-select/tests.xml) |
| 150% | 31/31 | 12.905 秒 | [日志](../../build_qa/entity-graph-select/scale150/tests.log) · [XML](../../build_qa/entity-graph-select/scale150/tests.xml) · [框选](../../build_qa/entity-graph-select/scale150/select-drag.png) · [确认窗口](../../build_qa/entity-graph-select/scale150/select-delete.png) |

在原有 26 项关联图专项测试基础上[新增 5 项](../../tests/integration/entity_graph_create.cpp)。

- 卡片部分重叠、反向拖框、追加、连续预览反选、Esc 恢复、单击清空。缩放平移后框选再整组粘贴，重复输出的灯仅复制一次，缺失目标不参与。拖动布局不改 MAP 原始字节。
- 两个同名接收方在原文中不相邻，删除前显示 6 条线和 2 个受影响实体。确认后只提交一次，清理普通目标和两条定时输出。撤销恢复原始字节及准确的实体编号，重做恢复删除结果。
- 混选中继和门，默认将固体转回世界。其他同名目标仍存在，保留组外引用。检查撤销前后的原始字节。
- 全图缩成色块并平移后反向框选，确认清单包含全部非世界实体。取消后修订号未变。
- 草稿修订号过期、空集合、无效成员、世界实体或无效引用字段均不提交。显式连同固体删除后，撤销一次可还原。

核对两档缩放的中文截图。脚本检查英、俄、日、韩四份 JSON，86 个关联图界面键均有唯一非空译文且占位符一致。部署工具提示缺少 Qt 自身的 `.deps/translations/catalogs.json`。

## 复现

从项目根目录使用 VS 2022 x64 开发者 PowerShell，按[构建准备和配置](entity-graph.md#复现)执行到 CMake 配置完成，改用新的 `$b='build_qa/entity-graph-select-repeat'`。本轮使用独立目录 `build_qa/entity-graph-select`。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*:EntityGraphCreate*.*:EntityGraphDelete*.*:EntityGraphCopy*.*:EntityGraphLayout*.*:EntityGraphSelect*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

[配置](../../build_qa/entity-graph-select/config.log)后，[首次构建](../../build_qa/entity-graph-select/build.log)时删除接口的调用方尚未改完，出现 C2664。补齐调用后[重新构建](../../build_qa/entity-graph-select/interim.log)，[加入测试](../../build_qa/entity-graph-select/check.log)并[首次通过](../../build_qa/entity-graph-select/first.log)。[改进提示](../../build_qa/entity-graph-select/verified.log)后两档通过，随后消除变量重名警告并以[最终构建](../../build_qa/entity-graph-select/final.log)复测。

## 范围与清理

未验证真实地图、超大选区性能、其他语言界面排版或游戏运行。没有性能估算。未运行全量回归，未打包或发布。

保留测试程序、运行依赖、报告、日志、XML 和上述截图。按[文件清单](../../build_qa/entity-graph-select/cleanup.csv)逐项核对路径、占用和文件长度，仅清理本轮产生的编译中间文件、临时缓存和无须保留的重复截图。

实际移除 509 个文件，按文件长度合计 602,234,530 字节（574.34 MiB），清单内残留 0 项。测试版哈希未变，报告所引用的 19 个文件链接均可读取。已检查 Git 状态和差异，`git diff --check` 通过。
