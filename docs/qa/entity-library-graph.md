# 实体仓库关联图专项验证 · 2026-12-22

从右侧「对象库」旁打开「实体仓库」。超过 20 个实体的组合默认进入「模块总览」，其余直接打开「实体关联图」。整套计时器含 3 个输入、200 个控制实体和 42 个显示实体。点标题折叠或展开，点击成员进入关联图。

![展开计时控制模块](entity-library-graph-modules.png)

图中是清零按钮、定时管理器及其输出。双击卡片可以编辑键值，双击连线可改支持的延迟。金点拖至蓝点连接，右键线可断开。按住左键从空白处拖动框选，支持整组移动、复制、粘贴、创建副本、删除和撤销。右上角显示指向当前地图的外部目标和在两处都找不到的静态目标。选择条目可定位发送方。动态目标不计入缺失。

![从模块打开清零实体的上下游](entity-library-graph-timer.png)

[加血板关联图](entity-library-graph-graph.png)的当前卡片会在左侧预览里高亮。点「在 3D 预览中定位」看大图，拖动旋转，滚轮缩放。单击门会回到关联图并显示门卡片。预览用 Vulkan 显示固体和点实体标记。数字或按钮的静态示意保留在「资源示意」页。

![加血板的 3D 预览](entity-library-graph-preview.png)

**副本和放置**　编辑使用独立草稿。模板参数在副本修改后锁定，先另存或还原再调整。切换组合时可拒绝丢弃修改。「另存组合…」在「我的组合」创建新条目，同名文件受保护。点击「在网格中放置」后还需在二维视图确认位置，整组一次撤销。取消仓库不会保存未另存的副本。

## 实测

基于 `3c8c9b9` 和已有未提交改动，保留 AGENTS.md 和前几轮关联图功能。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。仅使用合成 MAP、内存草稿及临时组合库。[测试版（已清理）](refine-1224.md#archive-entity-library-graph) SHA256 为 `56009E2ABB706D72417FDBD396D01213506D30A68612719CD6780802CB937595`。

| Qt 缩放 | 通过 | 用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 43/43 | 12.891 秒 | [日志](../../build_qa/entity-library-graph/tests.log) · [XML](../../build_qa/entity-library-graph/tests.xml) |
| 150% | 43/43 | 14.629 秒 | [日志](../../build_qa/entity-library-graph/scale150/tests.log) · [XML](../../build_qa/entity-library-graph/scale150/tests.xml) · [模块](../../build_qa/entity-library-graph/scale150/kit-modules.png) · [计时器](../../build_qa/entity-library-graph/scale150/kit-timer.png) · [加血板](../../build_qa/entity-library-graph/scale150/kit-graph.png) · [3D](../../build_qa/entity-library-graph/scale150/kit-preview.png) |

共用关联图 31 项、原有仓库 6 项和[新增仓库关联图 6 项](../../tests/integration/entity_library.cpp)。新增验证覆盖以下操作。

- 展开控制模块、选择成员、检查实际出图的渲染器为 Vulkan，点击预览中的门回到对应卡片。
- 将加血门的 `dmg` 改成 `-321`，撤销、重做再另存。检查新前缀 `abc_heal` 和内部连接，原模板保持原样，确认粘贴后一次撤销还原。
- 区分地图中存在的外部目标和缺失目标。复制后取消，核对地图和已保存组合的原始字节。
- 控制器保存和重新绑定前缀后逐字节比对，外部显示板接口和 `m_iszNewTarget` 保持正确。
- 从自动触发器拖线到定时管理器。框选后创建副本、批量删除和撤销。复核原连接与副本各自指向对应目标。
- 删除唯一点实体后禁用放置和另存。切换模板时拒绝丢弃，再撤销并核对原始字节。

查看两档计时器截图，长字段在卡片内省略，悬停可查看。英、俄、日、韩 JSON 的 141 个关联图和仓库界面键均有唯一非空译文且占位符一致。部署工具提示 Qt 自身缺少 `.deps/translations/catalogs.json`。

## 复现与过程记录

在项目根目录用 VS 2022 x64 开发者 PowerShell，按[构建准备和配置](entity-graph.md#复现)执行到 CMake 配置完成，第一行换为新的 `$b='build_qa/entity-library-graph-repeat'`。本轮独立构建目录为 `build_qa/entity-library-graph`。

```powershell
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EntityLibrary*.*:EditorLayoutTest.EntityGraph*:EntityGraphCreate*.*:EntityGraphDelete*.*:EntityGraphCopy*.*:EntityGraphLayout*.*:EntityGraphSelect*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

[配置日志](../../build_qa/entity-library-graph/config.log)。[首次并行构建](../../build_qa/entity-library-graph/build.log)跨越了 `prepareKit` 接口变更，链接新旧签名不匹配。完成[界面库重编](../../build_qa/entity-library-graph/interim.log)和[重新链接](../../build_qa/entity-library-graph/check.log)后原有 [37 项通过](../../build_qa/entity-library-graph/baseline.log)。接着验证[预览和保存](../../build_qa/entity-library-graph/initial.log)、[拖线与框选](../../build_qa/entity-library-graph/kit-first.log)。[首次运行第 43 项](../../build_qa/entity-library-graph/no-selection.log)时列表仍持有焦点，未选择卡片就向画布发送 Delete，删除未触发。测试改为先 Ctrl 单击唯一卡片并断言确认窗口确实打开。保留[原始失败 XML](../../build_qa/entity-library-graph/no-selection.xml)和[复测构建记录](../../build_qa/entity-library-graph/verified.log)。

## 范围与清理

未验证真实地图、游戏内触发效果、第三方模型与 SPR 的外观、超大组合性能和其他语言的界面排版。未做性能估算。未运行全量回归，未打包或发布。

保留测试程序、运行依赖、报告、日志、XML 和引用截图。按[清单](../../build_qa/entity-library-graph/cleanup.csv)核对项目内路径、重解析点、占用和文件长度，只删除本轮生成的编译中间文件、临时缓存和多余截图。

共移除 515 个文件，按文件长度实测合计 606,149,045 字节（578.07 MiB）。清单内残留 0 项，测试版哈希未变。复查报告中的 26 个文件链接均可读取，已检查 Git 状态、差异和空白符。
