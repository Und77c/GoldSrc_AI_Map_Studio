# 实体关联图复制粘贴专项验证 · 2026-12-22

打开「地图 → 实体关联图…」，按住 Ctrl 依次单击按钮、定时触发器和门。选中的卡片会高亮并显示勾号。下图中同一扇门有两条定时输出，点其中一张卡片就能选中门，整组共 3 个实体。

![选择按钮、定时触发器和门](entity-graph-copy-selection.png)

按 Ctrl+C 复制，再按 Ctrl+V。示例中按钮有一个固体，门有两个固体。把整组中心从 `40 8 16` 改到 `240 8 16`，这三个实体都沿地图 X 轴正向移动 200 个单位。也可以右键选择复制、粘贴或创建副本。

![粘贴位置](entity-graph-copy-placement.png)

新按钮指向 `manager_1_copy2`，因为 `manager_1_copy1` 已被占用。管理器两条输出都指向同一扇新门，延迟仍为 0 和 1.5 秒。红色的 `outside` 是本例特意保留的未匹配目标，紫色的 `!activator` 是动态目标。按 Ctrl+Z 可一次撤销整组，Ctrl+Y 重做。

![粘贴后的新机关](entity-graph-copy-result.png)

Ctrl+D 直接复制当前选择，向 X 轴正方向移动整组宽度向上取整再加 16 个单位。连续复制会继续分配可用的编号。该快捷键不覆盖 Ctrl+C 保存的内容。实体剪贴板位于当前地图窗口内，重新打开关联图可继续粘贴，未接入系统剪贴板。写盘仍需保存地图。

## 实测

基于 `3c8c9b9` 和现有未提交工作，保留 AGENTS.md 的既有修改、关联图和历史验证文件。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用项目合成房间、内存草稿和测试 FGD。[测试版（已清理）](refine-1224.md#archive-entity-graph-copy) SHA256 为 `BC78B1EC521E6CC56C4BBCD298871F9D85ABF9CCDEB6BFAE5EF6D5B2BD418426`。

| Qt 缩放 | 通过 | 总用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 21/21 | 9.082 秒 | [日志](../../build_qa/entity-graph-copy/tests.log) · [XML](../../build_qa/entity-graph-copy/tests.xml) |
| 150% | 21/21 | 9.798 秒 | [日志](../../build_qa/entity-graph-copy/scale150/tests.log) · [XML](../../build_qa/entity-graph-copy/scale150/tests.xml) · [坐标框](../../build_qa/entity-graph-copy/scale150/copy-placement.png) · [结果](../../build_qa/entity-graph-copy/scale150/copy-result.png) |

在原有 17 项关联图测试基础上[新增 4 项 GoogleTest](../../tests/integration/entity_graph_create.cpp)。

- 复制快照后删除原实体，粘贴时仍能识别自定义 FGD 名称和引用、同名目标和自引用。检查保留普通文本及外部引用、避开已被引用但尚未定义的名称、无坐标点的放置和越界拒绝。
- 发送鼠标及键盘事件复制三实体机关。核对原实体、门的两块固体、贴图、平移距离、延迟、重复输出键及动态引用。确认只提交一次，撤销和重做分别比对整份 MAP 字节。重做后按 Ctrl+D 再复制整组，核对编号及内部目标，单击空白处解除多选。
- 检查右键菜单、连续快速复制、取消粘贴、重新打开窗口后使用旧快照以及带小数的单点坐标。
- 空剪贴板、世界实体以及粘贴对话框打开期间的外部修订均不会产生意外副本。

[初测](../../build_qa/entity-graph-copy/first.log)通过后，改进连续复制的命名并补充断言，最终结果见上表。核对了两档中文截图和英、俄、日、韩内嵌 JSON 中 74 个关联图界面键，均有唯一非空译文，且占位符一致。Qt 部署工具提示缺少自身的 `.deps/translations/catalogs.json`。其他语言实际界面布局未验证。

## 复现

用 VS 2022 x64 开发者 PowerShell 从项目根目录执行[构建准备和配置命令](entity-graph.md#复现)，从第一行起改用新的 `$b='build_qa/entity-graph-copy-repeat'`。运行到 `cmake -S` 配置完成后，执行下方的专项测试。保留本轮[配置](../../build_qa/entity-graph-copy/config.log)、[首次构建](../../build_qa/entity-graph-copy/build.log)、[增量构建](../../build_qa/entity-graph-copy/check.log)和[最终构建](../../build_qa/entity-graph-copy/final.log)记录。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*:EntityGraphCreate*.*:EntityGraphDelete*.*:EntityGraphCopy*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 范围

点实体没有 `origin` 时以 `0 0 0` 为起点。只改写能识别的内部静态连接，动态目标、通配符和未知专用字段按原值保留。粘贴不会检测与其他几何的重叠。未估算性能收益，未验证所有模组、大地图耗时、真实地图或游戏内触发行为。未启动游戏或 HLDS，未运行完整回归，未打包或发布。

## 清理

保留测试版、必要依赖、测试程序、截图、日志和本报告。[本轮清单](../../build_qa/entity-graph-copy/cleanup.csv)仅涉及本次独立构建目录内的可重建文件。

核对绝对路径、重解析点和占用后，逐个删除 462 个编译中间文件及缓存，按文件长度共 594,200,802 字节（566.67 MiB）。复查清单中已删除文件残留 0 个，测试版摘要未变。编译服务仍在运行，暂留 `build_qa/entity-graph-copy/tmp/VBCSCompiler` 下 11 个缓存文件，共 2,242,352 字节。
