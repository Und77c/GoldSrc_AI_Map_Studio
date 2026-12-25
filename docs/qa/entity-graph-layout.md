# 实体关联图自由布局专项验证 · 2026-12-22

打开「地图 → 实体关联图…」，拖动卡片中间调整排版。卡片两端的圆点保留连线用途。按住 Ctrl 单击多张卡片，松开 Ctrl，再拖动其中一张。下图中两个绿色卡片为选中的实体，连线实时跟随。勾选「网格吸附」时，以被拖卡片的中心对齐网格，保留组内相对距离。按 Esc 取消正在进行的拖动。

![拖动两张卡片并吸附网格](entity-graph-layout-drag.png)

点「显示全部」显示地图中每个实体，按静态连接关系分列。下图有 11 个实体，中继器同时指向 6 盏同名灯。滚轮以指针为中心缩放，按住鼠标中键移动画布。低于 25% 时卡片简化为色块，单击色块放大。「适应窗口」将当前视图内的卡片放回可见范围。「聚焦当前实体」返回分页视图，适合查看每条引用、动态目标和缺失目标。

![全图展示同名目标和独立实体](entity-graph-layout-overview.png)

「自动排列」清除当前模式下的手动位置。拖动、自动排列、实体编辑按操作顺序用 Ctrl+Z 和 Ctrl+Y 撤销或重做。平移、缩放和适应窗口只用于浏览。关闭关联图时把布局保存在本机设置中。全图和聚焦视图分别记住排版，重新打开地图文件时会核对文件内容。

## 实测

基于 `3c8c9b9` 及原有未提交修改，保留 AGENTS.md 和此前的关联图工作。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用项目合成房间、内存草稿、测试 FGD 和每个测试独立的配置目录。[测试版（已清理）](refine-1224.md#archive-entity-graph-layout) SHA256 为 `31E2275586544579A6409D92C6E3B6573294820FC30A9FB6A9ABE5B3392A43BA`。

| Qt 缩放 | 通过 | 总用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 26/26 | 10.066 秒 | [日志](../../build_qa/entity-graph-layout/tests.log) · [XML](../../build_qa/entity-graph-layout/tests.xml) |
| 150% | 26/26 | 11.207 秒 | [日志](../../build_qa/entity-graph-layout/scale150/tests.log) · [XML](../../build_qa/entity-graph-layout/scale150/tests.xml) · [拖动](../../build_qa/entity-graph-layout/scale150/layout-drag.png) · [全图](../../build_qa/entity-graph-layout/scale150/layout-overview.png) |

在原有 21 项关联图专项测试基础上[新增 5 项](../../tests/integration/entity_graph_create.cpp)。

- 单卡片拖动、组内间距、取消、20 单位吸附、自动排列及撤销、关闭重开恢复。确认纯布局操作前后草稿修订号和 MAP 原始字节均未改变。
- 滚轮放大到 115%，卡片中心偏移不超过 2 个逻辑像素。检查中键平移、适应窗口，穿插创建副本与移动布局，验证撤销、重做的顺序及新操作清除重做分支。
- 确认全图包含超过一页的全部 11 个实体。检查全图拖动、缩小后隐藏卡片、单击色块回到 100%、适应窗口、重新打开时恢复位置，以及返回聚焦视图。
- 移动临时卡片，缩小并从卡片上中键平移。按缩放后的端口位置连接两个实体，撤销一次还原草稿，再撤销布局，确认没有额外地图修订。
- 先删除一个实体造成编号断档，用相同字节构建新文档，核对布局中的实体编号映射。文件内容不同或布局记录损坏时跳过恢复。

初次看图发现多盏同名灯按普通网格排列时连线交叉，改为按关联分列，并对照两档缩放截图检查。脚本核对英语、俄语、日语、韩语内嵌 JSON 中 81 个关联图界面键，均有唯一非空译文且占位符一致。部署工具提示 Qt 自身缺少 `.deps/translations/catalogs.json`。

## 复现

从项目根目录运行 VS 2022 x64 开发者 PowerShell，按[构建准备和配置](entity-graph.md#复现)执行到 `cmake -S` 配置完成，第一行改用新的 `$b='build_qa/entity-graph-layout-repeat'`。保留[配置](../../build_qa/entity-graph-layout/config.log)、[首次构建](../../build_qa/entity-graph-layout/build.log)、[增量一](../../build_qa/entity-graph-layout/check.log)、[增量二](../../build_qa/entity-graph-layout/layout.log)、[增量三](../../build_qa/entity-graph-layout/final.log)及[最终构建](../../build_qa/entity-graph-layout/verified.log)日志。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*:EntityGraphCreate*.*:EntityGraphDelete*.*:EntityGraphCopy*.*:EntityGraphLayout*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 范围

已实测在同一程序中关闭和重新打开关联图、重新解析合成文档和恢复布局数据。未单独验证退出进程后重启、超大地图性能、其他语言布局或所有交叉连线的可读性。全图合并同名目标的大规模连线，重复引用的详细参数可切回聚焦视图查看。未估算性能收益，未使用真实地图，未启动游戏或 HLDS，未运行完整回归，未打包或发布。

## 清理

保留测试版、依赖、测试程序、截图、报告及日志。[清单](../../build_qa/entity-graph-layout/cleanup.csv)只含本轮独立构建目录中的可重建文件。

核对绝对路径、重解析点和文件占用后，逐个删除 472 个编译中间文件和缓存，按文件长度实测合计 598,827,088 字节（571.09 MiB）。复查清单中已删除文件残留 0 个，测试版摘要未变。
