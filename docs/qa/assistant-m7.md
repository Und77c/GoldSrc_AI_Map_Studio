# M7 本机助手纠错与主动提示

## 2026-12-14 实测结果

- x64 与 x86 各通过 32 项相关单元测试和 101 项界面集成测试。原有禁用项 `VulkanReadback.DISABLED_FixedRoomTiming` 未计入。x64 另通过卡片重绘与内存、Vulkan 对照两项专项测试。未执行全部项目测试。
- 上次未通过的 `AssistantQuestions.CoachCorrectsSoloDoorWithoutClearingAValidButton` 在两个架构均通过，各额外连续复测 5 次也通过。保留原断言，新增按钮被记住时可直接连接、清除选择后旧候选失效、其他地图快捷键不受影响等检查。
- M6 两组题各 60/60。M7 新题首次 59/60。第 59 题“介绍三种家常菜”因“三种”误命中教程，已补单元测试并过滤无主题含义的数量词，保留带有数量的制图问题。两个架构的三组题复测均为 180/180。复测题已参与调试，不能据此推算实际用户成功率。
- 现有资源浏览器把多种预览并入一个窗口，原多语言布局测试只数独立对话框，三种语言均报 12 个，预期至少 14 个。改为保留至少 12 个独立窗口，要求资源浏览器可见且有 4 个页签，按实际检查的工具页计数，保留至少 14 页的断言。此次未修改资源浏览器产品代码。

### x64 响应时间

每节课切换工具 100 次，画方块、绑定门板、按钮开门的卡片重绘 P95 分别为 12.66、12.20、10.14 毫秒。预热后再进行 1,000 次本机问答，整个测试进程私有提交量从 345.49 到 344.49 MiB。不能推算助手独占内存或长时间运行情况。

使用 NVIDIA GeForce RTX 5070 的 Vulkan 后端与 480 × 270 固定视口。六轮固定视点截图逐像素一致，点选结果和草稿字节一致。时间单位为毫秒。

| 指标 | 关闭中位数 | 开启中位数 | 变化 | 关闭 P95 | 开启 P95 | 变化 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 帧间隔 | 0.3167 | 0.3159 | −0.25% | 0.5037 | 0.4998 | −0.77% |
| 点选事件处理 | 0.5000 | 0.4453 | −10.94% | 0.8072 | 0.7374 | −8.65% |
| 另测点选至重绘及事件处理 | 9.7203 | 10.3508 | +6.49% | 11.1386 | 11.4403 | +2.71% |

四项原定指标在本机没有超过 5% 增幅。计入后续重绘的额外指标，中位数多 0.63 毫秒，增幅超过 5%。各轮计时存在波动，不能据此断言助手会加速点选。

### 解压和启动

| 试用包 | ZIP 字节 | 解压字节 | 文件数 | 启动自检 |
| --- | ---: | ---: | ---: | --- |
| GAMS-M7-x64.zip | 79,818,507 | 186,685,649 | 456 | 通过 |
| GAMS-M7-x86.zip | 99,701,119 | 228,909,268 | 631 | 通过 |

x64 按十进制 200 MB 限额还剩 13,314,351 字节，比 M6 增加 48,429 字节。差值包含工作区其他已有改动。x86 无此限额。已核对主程序与 MCP 程序架构、ZIP 完整性、解压总字节和工具集内容。x64 的 27 份和 x86 的 18 份编译工具文件与本机 beta.18 原包逐份一致。

两版均在 Windows x64 上实测，未验证独立 32 位操作系统、真人首次跟练及真实模型。未访问真实地图、启动游戏或运行 HLDS。此版本只做本机提示。

## 原因与复现

在右侧助手选择「选课 → 新开按钮练习场」。单击门板，暂停后继续，单击按钮，再单击门板。再按住 Ctrl 加选按钮，修改本图的清除选择快捷键。M7 初版在第 2 次单击门板和改键后有 4 条断言失败。两处原因分别是以下行为。

- `MapEditor::selectHit` 允许两个普通单击形成有效连接候选，当前可见选区可以只剩门板。原提示直接进入第 3 步，没有解释按钮仍被记住。现在保留连接快捷键和已有目标警告，在未修改的练习场指出记住的按钮。清除选择后不再沿用旧候选。
- 多地图窗口共享视图区，第一张顶视图的清除选择命令可能属于别的文档。`LessonFocus` 改为从当前编辑器所属窗口取命令，并跟踪快捷键变化。单选、明确反选、框选使用各自的证据。

[界面测试](../../tests/integration/assistant_questions.cpp)用 Qt 真实控件执行单击、加选、暂停、改键、清空和重新选择。核对高亮、提示、进度、按键、焦点和草稿原始字节。测试使用内置合成草稿。提示只读，不替用户连接。自动标记仅用于未改动的内置按钮练习，暂停时消失。用户可按「我卡住了」请求额外帮助。

## 复测方法

使用项目内 `build_qa/assistant-m7-x64` 和 `build_qa/assistant-m7-x86` 的独立构建，MSVC 2022、C++20、Qt 6 Widgets、Ninja Release，模型和对照视口分别设置 `GAMS_LOCAL_TUTOR_MODEL=OFF` 与 `GAMS_VIEWPORT_LAB=OFF`。在对应架构的开发环境中运行，Qt 运行库与插件路径应匹配。以下以 x64 为例。

```powershell
$b = (Resolve-Path 'build_qa/assistant-m7-x64').Path
cmake --build $b --target gams gams_ui_tests gams_tests -j 7
$env:GAMS_ASSISTANT_QA = $b
& "$b/gams_tests.exe" '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantQuestions.CoachCorrects*:AssistantQuestions.IndirectRequests*:AssistantAcceptance.*ChineseRouting'
if (!(Test-Path -LiteralPath "$b/grid.map")) {
    python tests/fixtures/viewport_grid.py "$b/grid.map"
}
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$b/grid.map"
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantAcceptance.CardPaintAndMemory:AssistantAcceptance.VulkanComparison'
python -X utf8 tests/fixtures/assistant_metrics.py $b
```

中文问法按[合成场景](../../tests/integration/assistant_acceptance.cpp)逐题预先标注。原两组已经用于修正规则。[M7 新题](../../tests/fixtures/assistant_m7.tsv)包含 60 种表述，SHA-256 为 `61e8b59a9118d46e9e17675a911ac709af116292840e06e6aaf7af2f567c9c0e`。分流正确表示命中预期的课程、选项、诊断、追问或范围外回复，未衡量答案质量。天气预报类问题可以直接返回缺少依据，地图降雨效果仍走教程检索。

计时采用 [M6 的采样方式](assistant-m6.md)。开启和关闭各 3 轮，每轮 1,000 帧和 100 次点选。点选事件处理与后续重绘分别记录。P95 为按耗时升序排列后第 95 百分位，卡片目标不超过 100 毫秒，帧间隔和点选事件处理中位数与 P95 增幅目标各不超过 5%。
