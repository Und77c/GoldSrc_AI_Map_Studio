# M31 中文助手改口与追问

2026-12-15 · x64 Release · MSVC 2022、Qt 6.8.1、CMake Ninja、GoogleTest

## 试一下

1. 选中一个实体，问「只看下游，别查上游」。换选后，再问「别看上次编译，只看它的下游」。如果「它」有两个可能的对象，助手会列出两个编号。
2. 输入「别看上次编译，只查全图」。有故障时接着问「第一条怎么修」「再查一次」。本次列表只看草稿，即使有编译记录也不会把它插到第一条。
3. 输入「先别看编译日志，查一下那个」，等助手询问范围，再答「就查整张地图吧」。要重新包含编译证据，可以另问「排查整图故障」。

## 实测

| 题组 | 改动前 | 首次运行新版 | 最终回归 |
| --- | ---: | ---: | ---: |
| [调试题](../../tests/fixtures/assistant_m31.tsv) | 15/60 | 60/60 | 60/60 |
| [留出题](../../tests/fixtures/assistant_m31_fresh.tsv) | 未运行 | 60/60 | 60/60 |
| M30 两组原题 | 120/120 | 120/120 | 120/120 |

[面板测试](../../tests/integration/assistant_acceptance.cpp) 每题新建面板，用只有 worldspawn 和一个指向缺失目标的按钮的合成草稿。按最后一条回复、课程回调或澄清提示判定分流。两组各 60 题均由开发时编写，和其他助手 TSV 没有逐字重复。题型和说法有重叠。

- 改动前，调试题中不需要编译记录的问句共调用了 9 次模拟读取函数。最终四组题中，查询编译记录的题每题读一次，其余题均为零次。测试同时检查返回的标记、草稿字节、撤销状态和是否误报连接成功。
- 另用一份合成编译错误和一条草稿里的断链做连续追问。默认整图检查能看到两者。拒绝编译结果后，只看到草稿问题。按编号查看、复查和重新明确请求整图检查均核对实际回复。
- 连续对话还验证同一范围既要求检查又要求跳过、两个方向冲突、多选、换选、暂停和漫游状态。未运行真实编译。

相关单元测试 70/70、界面与集成测试 201/201 通过，后者含 10 项专项测试和 1 项 Vulkan 读回测试。`gams.exe --smoke-test` 退出码 0。工作区记录在 `build_qa/assistant-m31-x64` 下的 `red`、`first`、`ui` 和 `unit` 目录。

## 复测

在项目根目录使用已配置的测试构建。以下命令使用新的结果目录，输出 JSON 包含错题和非预期读取次数。

```powershell
$b = 'build_qa/assistant-m31-x64'
cmake --build $b --target gams gams_ui_tests gams_tests -j 8
$env:PATH = (Resolve-Path '.deps/bin').Path + ';' + $env:PATH
$env:QT_QPA_PLATFORM = 'windows'
$env:GAMS_ASSISTANT_QA = (New-Item -ItemType Directory "$b/recheck" -ErrorAction Stop).FullName
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantAcceptance.M31*:AssistantAcceptance.M30*ChineseRouting:AssistantQuestions.M27*'
& "$b/gams_ui_tests.exe" '--gtest_filter=Assistant*.*:FirstMap*.*:WorkshopLessons.*:DoorLesson.*:DoorGuidance*.*:LessonFocus.*:TutorPanel*.*:EntityGuide.*:VulkanReadback.OpaqueFramesSkipUnusedPlanesAndRestoreThemForOverlays-AssistantAcceptance.VulkanComparison:AssistantAcceptance.CardPaintAndMemory:AssistantAcceptance.CoachTurnTiming'
& "$b/gams_tests.exe" '--gtest_filter=SelectedBrush.*:PlayerClearance.*:MapDiagnostics.*:Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*:TerrainSeam.*'
& "$b/gams.exe" --smoke-test
```

**范围**　仅验证固定中文问法和合成场景。成绩衡量请求分流，不能推算所有问法的命中率、整段回答的正确率或真人学习效果。规则限于可识别的检查范围和最多两个短句。未验证 x86、真实地图、游戏、性能变化或项目全量测试。未调用模型，未打包。
