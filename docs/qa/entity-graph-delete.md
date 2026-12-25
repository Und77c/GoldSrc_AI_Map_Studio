# 实体关联图删除专项验证 · 2026-12-22

在「地图 → 实体关联图…」右键卡片选「删除实体」，或在卡片获得焦点后按 Delete。确认前看清实体编号和连线影响，回车默认取消。「从画布移除」仍只收起临时卡片。

下例中删除的是中继器。它有 3 条来自其他实体的引用，另有 1 条输出和 1 条自引用。确认框显示移除 5 条连线、影响 3 个其他实体，清理 3 个字段。删除后按一次 Ctrl+Z 可恢复原始 MAP 字节，Ctrl+Y 可重做。

![中继器和影响范围](entity-graph-delete-relay.png)

如果还有一盏同名灯，开关指向这个名称的字段会保留。

![同名目标仍有效](entity-graph-delete-shared.png)

下例中的门由两块固体组成。默认保留两块固体，解除绑定后它们归世界实体所有。主动选择红色选项才会连同几何一起删除。两种操作都只更新当前草稿，写盘仍需保存地图。

![保留两块固体](entity-graph-delete-door.png)

![选择连同固体一起删除](entity-graph-delete-all.png)

## 实测

基于 `3c8c9b9` 和现有未提交改动，保留原有 AGENTS.md、关联图和历史验证文件。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用合成房间、测试 FGD 及内存草稿。[测试版（已清理）](refine-1224.md#archive-entity-graph-delete) SHA256 为 `B3D4FE6FE6D7509F066EB44EE6AD39066BC1869C05732F200DBF0CD700447003`。

| Qt 缩放 | 通过 | 总用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 17/17 | 7.734 秒 | [日志](../../build_qa/entity-graph-delete/tests.log) · [XML](../../build_qa/entity-graph-delete/tests.xml) |
| 150% | 17/17 | 8.746 秒 | [日志](../../build_qa/entity-graph-delete/scale150/tests.log) · [XML](../../build_qa/entity-graph-delete/scale150/tests.xml) · [保留固体](../../build_qa/entity-graph-delete/scale150/delete-door.png) · [一并删除](../../build_qa/entity-graph-delete/scale150/delete-all.png) |

在 12 项关联图专项测试基础上[新增 5 项删除测试](../../tests/integration/entity_graph_create.cpp)，实际检查如下。

- 核心层拒绝删除世界实体、旧修订号和重复字段。构造缺失世界实体的样例，在清理引用后让固体转换失败，原草稿字节和修订号保持不变。
- 右键删除中间行，清理普通目标与两条定时输出，保留其他输出、延迟和动态目标。检查自引用计数、固定卡片、历史返回、快捷键撤销后的原始字节和重做。
- 用 Delete 删除两个同名目标中的一个，另一个仍可接收。检查搜索框 Delete、回车取消、世界实体菜单禁用和快捷键保护。
- 检查门的两种处理方式。保留时逐块核对源码字节，连同固体删除时检查世界固体数量。两次撤销均完整恢复原始字节，重做时再次检查数量及实体归属。
- 确认期间从外部改变草稿，旧确认无法继续删除。

[首轮日志](../../build_qa/entity-graph-delete/first.log)记录 16/17 通过。新增用例在发送快捷键后立即检查撤销结果，早于按钮完成动作。改为等待关联图激活和草稿修订号变化，保留字节和焦点断言，[复测](../../build_qa/entity-graph-delete/second.log)通过。截图检查后加宽了确认按钮，再做上表两档验证。脚本核对英、俄、日、韩内嵌 JSON 中的 63 个关联图界面键，均有唯一非空译文且占位符一致。Qt 部署工具提示缺少自身的 `.deps/translations/catalogs.json`。

## 复现

从项目根目录使用 VS 2022 x64 开发者 PowerShell，按[构建准备和配置](entity-graph.md#复现)运行到 `cmake -S` 配置完成，改用新的 `$b='build_qa/entity-graph-delete-repeat'`。保留本轮的[配置](../../build_qa/entity-graph-delete/config.log)、[初次构建](../../build_qa/entity-graph-delete/build.log)、[增量一](../../build_qa/entity-graph-delete/check.log)、[增量二](../../build_qa/entity-graph-delete/checked.log)和[最终构建](../../build_qa/entity-graph-delete/final.log)日志。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*:EntityGraphCreate*.*:EntityGraphDelete*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 范围

自动清理只涉及关联图能识别且因本次删除失去最后一个目标的静态引用。动态目标、通配符和原本已失效的外部引用保持原样。未估算性能收益，未验证所有模组字段、其他语言布局、真实地图和游戏内触发效果。未启动游戏或 HLDS，未运行完整回归，未打包或发布。

## 清理

保留测试版、所需依赖、测试程序、报告、截图和日志。[本轮清单](../../build_qa/entity-graph-delete/cleanup.csv)仅含独立测试目录内的可重建文件。

核对绝对路径、重解析点和文件占用，逐个删除 460 个编译中间文件和缓存。按文件长度实测共 591,204,702 字节（563.82 MiB），复查清单中已删除文件残留 0 个，测试版摘要未变。编译服务仍在运行，暂留 `build_qa/entity-graph-delete/tmp/VBCSCompiler` 内 11 个缓存文件，共 2,242,352 字节。
