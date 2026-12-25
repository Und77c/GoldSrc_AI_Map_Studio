# 实体关联图与仓库删除专项验证 · 2026-12-22

## 看一条触发路线

「简化连线」默认开启。单击控制器，向左看谁触发它，向右看它控制哪些实体。蓝色折线表示右侧的中继器又触发了控制器。对比[改动前的同一张图](../../build_qa/graph-clarity/baseline/trace-direct.png)，两盏灯从控制器下方移到了右侧。

![控制器、两盏灯和回路](graph-clarity-trace-direct.png)

勾选「整条关联链」可看到[另一个也能开灯的触发器](graph-clarity-trace-chain.png)。取消「简化连线」即可显示全部连线。已有手动布局保持优先，点「自动排列」可以重排。

内置计时器保留 245 个实体，分为 3 个输入、200 个控制和 42 个执行实体。静态连线超过 48 对时先显示当前实体的线。图中开始按钮有 4 条输出。[原图](../../build_qa/graph-clarity/baseline/kit-whole.png)与[单击后](../../build_qa/graph-clarity/scale150/kit-trace.png)可对照查看。

![计时器按输入、控制、执行分区](graph-clarity-kit-whole.png)

## 删除保存的实体

在「实体仓库 → 我的组合」下选中一份记录，点「删除组合…」。确认后永久删除这一份文件，关闭仓库或按 Ctrl+Z 无法恢复。默认取消。已放置的实体和内置模板不受影响。[删除后的列表](graph-clarity-kit-remaining.png)显示另一份记录。

![确认前提示副本有未保存修改](graph-clarity-kit-delete-confirm.png)

## 实测

基于 `3c8c9b9` 和已有未提交改动，Windows x64、MSVC 2022、Qt 6.8.1 Widgets、C++20、Ninja Release、GoogleTest 1.15.2。输入仅含合成房间、内存文档、内置组合与临时仓库。[测试版（已清理）](refine-1224.md#archive-graph-clarity) SHA256 为 `4D70B78800AB8E172DA9A92977424B27885E17C3A8E6E829C9A417077F39897A`。

| Qt 缩放 | 专项结果 | 用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 25/25 | 8.751 秒 | [日志](../../build_qa/graph-clarity/scale100/tests.log) · [XML](../../build_qa/graph-clarity/scale100/tests.xml) |
| 150% | 25/25 | 9.527 秒 | [日志](../../build_qa/graph-clarity/scale150/tests.log) · [XML](../../build_qa/graph-clarity/scale150/tests.xml) · [计时器](../../build_qa/graph-clarity/scale150/kit-whole.png) · [确认框](../../build_qa/graph-clarity/scale150/kit-delete-confirm.png) |

- [关联图用例](../../tests/integration/entity_graph_create.cpp)覆盖同名多目标、反馈环、隐藏线的绘制与鼠标命中、间接关联、缩放、恢复布局及框选。旧版控制器和灯的横坐标均为 400。[基线](../../build_qa/graph-clarity/baseline/tests.log)有 3 项不满足新增断言，包含两个缺少入口的用例。初改时[回路让输入与控制器同列](../../build_qa/graph-clarity/first/tests.log)。改为保留已到达的输入深度，复测[25 项通过](../../build_qa/graph-clarity/check/tests.log)，再调整跨列线并完成上表验证。
- [仓库用例](../../tests/integration/entity_library.cpp)检查内置项禁删、回车默认取消、提示未保存副本、删除后只剩另一条且内容逐字节不变、删除最后一项、同名重存、文件被移走后报错并保留界面和副本、拒绝路径和空格别名。还检查计时器全选数量、切换简化模式后画面恢复、组合保存和 Vulkan 预览联动。
- 检查英、俄、日、韩 JSON 中新增的 8 个界面键，均唯一、非空且占位符一致。Qt 部署工具报告缺少自身的 `.deps/translations/catalogs.json`。未验证其他语言排版。

## 复现与范围

从 VS 2022 x64 开发者 PowerShell 进入项目根目录，按[构建准备](entity-graph.md#复现)使用新的 `$b='build_qa/graph-clarity-repeat'` 执行到 CMake 配置结束。本轮保留[配置](../../build_qa/graph-clarity/config.log)、[首次构建](../../build_qa/graph-clarity/build.log)、[增量一](../../build_qa/graph-clarity/update.log)、[增量二](../../build_qa/graph-clarity/retry.log)和[最终构建](../../build_qa/graph-clarity/verified.log)。

```powershell
cmake --build $b -j 10 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EntityGraphHighlight.*:EntityGraphLayout*.*:EntityGraphSelect.Overview*:EntityGraphSave*.*:EntityLibraryGraph.*:EntityLibrary.PanelPlaces*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

48 对是界面简化阈值，未估算性能收益。折线利用卡片间距，复杂回路或手动重叠的卡片仍可能遮挡连线。未测试真实地图、用户仓库、进程间并发改写或游戏内行为。未运行全量回归、启动游戏或 HLDS、打包或发布。

## 清理

保留测试版、运行依赖、测试程序、报告引用与日志。清理范围限定为本轮新建的 `build_qa/graph-clarity` 下的可重建文件，按[文件清单](../../build_qa/graph-clarity/cleanup.csv)核对。

核对项目内绝对路径、重解析点、文件大小和占用后，移除 527 个中间文件、缓存和重复截图。等待编译服务自行退出后再移除 11 个临时分析器文件。共 538 个文件，按文件长度实测合计 620,427,119 字节（591.69 MiB）。清单残留 0 项。测试版摘要未变，报告中的 27 个文件链接可读取，Git 差异空白检查通过。
