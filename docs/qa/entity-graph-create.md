# 在实体关联图里创建实体 · 2026-12-22

在「地图 → 实体关联图…」中，从按钮右侧的金点拖到空白处，输入「定时触发器」。选择 `multi_manager`，确认地图坐标后点「创建并连接」。要单独创建，可右键空白处选「创建实体…」。要把地图里已有的实体放到图上，点「加入画布…」。

![搜索定时触发器并填写坐标](entity-graph-create-new-manager.png)

新实体在中间。此例中程序生成了名字 `manager_1`，同时填入按钮的 `target`。双击新实体可编辑属性。创建和连线可以一起撤销，之后单独修改的属性有自己的撤销记录。改动留在草稿中，写盘仍需保存地图。

![按钮连到新建的定时触发器](entity-graph-create-manager-connected.png)

创建门时，选择要绑定的世界固体。此例中只把编号 6 的方块变成平移门，其他固体仍属于世界。未选固体时无法确认。

![选择平移门和要绑定的世界固体](entity-graph-create-new-door.png)

## 实测

以 `3c8c9b9` 和现有未提交修改为基础，保留原有 [浏览](entity-graph.md)、[属性](entity-graph-edit.md)和[拖线](entity-graph-wire.md)功能。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用合成房间、内存草稿和测试 FGD。[测试版（已清理）](refine-1224.md#archive-entity-graph-create) SHA256 为 `E4D9C752A87252562F55DDDFE249E50BD0EF58D2581A7F6AC25BA1BED8E92077`。

| Qt 缩放 | 通过 | 总用时 | 记录 |
| --- | --- | --- | --- |
| 100% | 12/12 | 6.314 秒 | [日志](../../build_qa/entity-graph-create/tests.log) · [XML](../../build_qa/entity-graph-create/tests.xml) |
| 150% | 12/12 | 6.787 秒 | [日志](../../build_qa/entity-graph-create/scale150/tests.log) · [XML](../../build_qa/entity-graph-create/scale150/tests.xml) · [选门](../../build_qa/entity-graph-create/scale150/new-door.png) · [连接结果](../../build_qa/entity-graph-create/scale150/manager-connected.png) |

在已有 7 项关联图测试上新增 [5 项 GoogleTest](../../tests/integration/entity_graph_create.cpp)。

- 空白处右键创建灯光，验证中英文说明、大小写不同的类名、无效坐标、小数坐标、撤销、重做及地图定位。
- 从按钮拖出，验证列表排除不兼容的灯光，选择定时触发器后仅提交一次。双击修改坐标，分别撤销修改和创建，重做恢复连接及名称。
- 从中继器拖出，选择已有方块创建平移门，检查归属和连接。撤销后核对原始 MAP 字节完全相同，再重做。
- 取消窗口无变化。窗口打开期间外部更新草稿，旧窗口不能再提交创建。
- 核心层检查修订号、固体归属、默认值、已有普通目标、定时输出已满时的失败回滚、历史记录及实体编号。

检查了中文截图中的选中高亮、固体数量和生成的连线。脚本核对英文、俄文、日文、韩文内嵌 JSON 中的 55 个关联图界面键，译文均唯一、非空且占位符一致。Qt 部署工具提示缺少自身的 `.deps/translations/catalogs.json`。未验证其他语言的实际界面布局。

## 复现

用 VS 2022 x64 开发者 PowerShell 从项目根目录运行[构建环境和配置命令](entity-graph.md#复现)，将 `$b` 设为新的 `build_qa/entity-graph-create-repeat`，执行到 `cmake -S` 配置完成，再运行以下命令。本轮保留[配置](../../build_qa/entity-graph-create/config.log)、[首次构建](../../build_qa/entity-graph-create/build.log)、[增量一](../../build_qa/entity-graph-create/check.log)、[增量二](../../build_qa/entity-graph-create/checked.log)和[最终构建](../../build_qa/entity-graph-create/final.log)记录。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*:EntityGraphCreate*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 范围

点实体来自当前 FGD 或编辑器缺省列表，中英文搜索取决于已有说明及别名。固体实体限编辑器可绑定的类型，拖线沿用 Ctrl+K 支持的配对。未验证全部模组、自定义类型的双语名称或游戏内触发效果。未估算性能收益。未使用真实地图，未启动游戏或 HLDS，未运行完整回归，未打包或发布。

## 清理

保留测试版、依赖、测试程序、报告、日志和截图。[本轮清单](../../build_qa/entity-graph-create/cleanup.csv)仅覆盖独立测试目录内的中间文件和临时缓存。

核对路径、重解析点和文件占用后，逐个清理 461 个文件，按文件长度合计 590,105,300 字节（562.77 MiB）。清单中已删除文件复查残留 0 个，测试版摘要与清理前一致。编译服务仍在运行，暂留 `build_qa/entity-graph-create/tmp/VBCSCompiler` 下 11 个缓存文件，共 2,242,352 字节。
