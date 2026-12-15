# M32 复杂目标和多轮计划

2026-12-15 · x64 Release · MSVC 2022、Qt 6.8.1、CMake Ninja、GoogleTest

## 实测

[40 组固定对话](../../tests/fixtures/assistant_m32.tsv) 中有 8 组单轮和 32 组多轮，最长连续输入四句再确认。每行第一列是预期计划，其余各列按顺序输入。加号连接房间检查项，大于号连接阶段。`none` 表示不应提供可开始的计划。

| 版本 | 结果 | 例子 |
| --- | ---: | --- |
| 工作区基线 | 14/40 | 拒绝的样例符合预期，26 组应提供计划的题目均未得到完整计划 |
| 首轮 | 39/40 | 「去掉灯和亮度」先连带移除了亮度检查，又把重复删除判成了失败 |
| 修正后 | 40/40 | 同一次移除允许重复提及已连带删除的检查项 |

[GoogleTest](../../tests/integration/assistant_goals.cpp) 每组清空上次文档的对话状态，逐句检查没有提前启动、草稿字节未变、未产生撤销。最后检查开始按钮，并发送「开始任务」，比较实际回调收到的课程、房间检查项和全部后续阶段。另测按当前编号移动、删除和替换阶段，跨文档清理、恢复、无效组合、额外对象、口语和旧计划失效。原有 M14 的 120 题、M15 的 48 题以及 M30、M31 的 240 题一并回归。

最终通过相关单元测试 70 项、界面与集成测试 207 项（含 Vulkan 读回）。独立启动检查退出码 0。工作区日志见 `build_qa/assistant-m32-x64` 下的 `red`、`first`、`second`、`final` 和 `final-unit`。

这些题用于调试，成绩只代表固定输入下的计划结构和拒绝行为。尚未评估陌生说法、真人学习效果、真实地图、游戏效果、x86、性能变化或项目全量测试。没有调用模型或执行真实地图编译，未打包。

## 教程经验和项目证据

按 [catalog.json](../../resources/tutorials/catalog.json) 的 door、light、leak 主题检索，用 [reading.json](../../resources/tutorials/reading.json) 对应 URL 的 SHA-256 核对本机正文，三篇均一致。[离线复现](../../services/tutorials/README.md#本机原文与离线复现)

- TWHL [Doors](https://twhl.info/wiki/page/Tutorial:_Doors) 第 11 至 15、27 至 37 行说明门板绑定和按钮目标的关系。对应的两项课程同时出现时，应先准备门板，再核对按钮连接。
- TWHL [The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting) 第 19 行解释点光源的颜色与强度字段。检查亮度需要有灯。
- TWHL [How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) 第 21、79 行说明外壳和实体原点的位置关系。新房间的出生点和灯仍使用房间内的检查项。

教程没有规定阶段数量、顺序编辑方式或支持对象数量。这些限制来自 GAMS [任务解析](../../apps/desktop/assistant_goals.cpp) 和 [房间跟练](../../apps/desktop/first_map.cpp)。本轮验证的是合成草稿上的预览和任务传递，没有据此判定任何用户地图合格。

## 复测

从项目根目录进入配置好 MSVC 环境的 PowerShell，使用已配置的构建目录。专项测试是界面组的子集。

```powershell
$b = 'build_qa/assistant-m32-x64'
cmake --build $b --target gams gams_ui_tests gams_tests -j 7
$env:PATH = (Resolve-Path '.deps/bin').Path + ';' + $env:PATH
$env:QT_QPA_PLATFORM = 'windows'
$env:GAMS_ASSISTANT_QA = (New-Item -ItemType Directory "$b/recheck" -ErrorAction Stop).FullName
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantGoals.M32*:AssistantGoals.OrderedChinesePlans:AssistantGoals.ChineseIntentCases'
& "$b/gams_ui_tests.exe" '--gtest_filter=Assistant*.*:FirstMap*.*:WorkshopLessons.*:DoorLesson.*:DoorGuidance*.*:LessonFocus.*:TutorPanel*.*:EntityGuide.*:VulkanReadback.OpaqueFramesSkipUnusedPlanesAndRestoreThemForOverlays-AssistantAcceptance.VulkanComparison:AssistantAcceptance.CardPaintAndMemory:AssistantAcceptance.CoachTurnTiming'
& "$b/gams_tests.exe" '--gtest_filter=SelectedBrush.*:PlayerClearance.*:MapDiagnostics.*:Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*:TerrainSeam.*'
& "$b/gams.exe" --smoke-test
```
