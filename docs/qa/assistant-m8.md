# M8 本机跟练验收

## 怎样试用

右侧「AI 助手 → 选课」现有八节课。输入「教我做个房间」即可开始。要单独练习，请再点「选课 → 新开本课练习图」。该入口创建另一份草稿。完成一课后，用箭头继续，或自己选课。跟练不会代替用户编辑、保存或编译。

| 课程 | 操作 | 助手能核对的结果 |
| --- | --- | --- |
| 搭建空心房间 | Shift+B 创建方块，Enter 确认。单选普通方块后按 Ctrl+H，检查预览再生成墙体 | 本课中实际提交了墙体，无法据此证明整图没有泄漏 |
| 给墙面贴图 | Shift+T 选不同纹理，Shift+A 进入面纹理工具，在三维视图右键点目标面 | 该面实际改写了纹理名。左键取样、同名重贴和未应用的选择不计入。WAD 中的图像需另查 |
| 检查点光源亮度 | 先放置或单选 light，Alt+Enter 查看 _light | 核对本课要求的四个显式数值，颜色各为 0–255，亮度依据编辑器预览范围检查，零亮度或全黑另提示。旧格式不自动改写，不推算光照效果 |
| 排查编译错误 | 询问「教我排查编译错误」。按 Alt+F3 查看消息或问上一次编译结果 | 只核对当前文档、版本与完整输入。无记录、编译中、过期、派生、取消、超时、错误、泄漏和警告分别提示。报告干净且状态成功时完成 |

练习链依次为房间、贴图、放置点光源、亮度、编译排错。原有方块、门板、按钮连接三课仍可使用。房间和纹理完成记录按本课提交后的完整内容摘要核对，撤销后退回，重做恢复。若继续改动了其他内容，助手也会重新要求核对。建议直接点击下一课。贴图课只核对面纹理工具右键提交，未覆盖批量替换、导入或其他软件的结果。

## 教程与实测依据

按本地 [catalog.json](../../resources/tutorials/catalog.json) 匹配制图主题，用 [reading.json](../../resources/tutorials/reading.json) 中的 URL 和 SHA-256 校验本机缓存全文，以下列出摘要前 12 位。[离线复现方法](../../services/tutorials/README.md)。教程只提供教学思路。快捷键、完成进度和当前操作从 GAMS 控件、草稿与报告获取。

| 文章 | 哈希前缀 | 采用的经验 |
| --- | --- | --- |
| [TWHL · In the Beginning Part 1](https://twhl.info/wiki/page/Tutorial:_In_the_Beginning_Part_1) | 1502b8e9aeff | 从普通固体开始制作内部空间 |
| [TWHL · In the Beginning Part 3](https://twhl.info/wiki/page/Tutorial:_In_the_Beginning_Part_3) | 7b12e7c39224 | 选用纹理和贴到墙面是两个操作 |
| [The303 · GoldSrc Textures Part 1](https://www.the303.org/tutorials/gold_texture_p1.htm) | e2eb0603796b | 贴图名与外部 WAD 的关系 |
| [TWHL · The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting) | 31a7f36116f0 | 分别说明颜色和强度 |
| [TWHL · Compiling Introduced](https://twhl.info/wiki/page/Tutorial:_Compiling_Introduced) | fe489086c360 | 区分几何、可见性和光照等编译阶段 |
| [TWHL · How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) | 523027b12e67 | 实体是排查线索，沿点文件检查开口 |
| [ZHLT 常见错误](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html) | fdf335155987 | 按报告中的错误类型分流 |

## 2026-12-14 实测

Windows x64 环境，MSVC 2022、C++20、Qt 6 Widgets、Ninja Release。两个架构各通过 32 项单元、108 项界面集成测试。原有禁用项 VulkanReadback.DISABLED_FixedRoomTiming 未启用。x64 另通过两项专项测量。使用内置练习图、合成几何、模拟报告和既有模拟编译测试。没有启动真实游戏、HLDS 或真实模型。

[新增的 5 项测试](../../tests/integration/workshop_lessons.cpp)覆盖选课、同一工作区新增练习、取消和确认掏空、真实三维右键贴图、撤销与重做、缺省与重复字段、非法数值和模拟 F9 状态。加测时曾发现“教我给墙换个纹理”没有选中贴图课，清空选区后旧灯仍显示完成。两项已修复并复测。中文、英语、俄语、日语、韩语的八个课程入口全部验证。原有 180 条中文问法回归通过，不能推断陌生问题的准确率。

### x64 Vulkan 对照

沿用 [M6 方法](assistant-m6.md)，固定 480 × 270 视口和 24 × 24 合成方块网格。Vulkan 实测 NVIDIA GeForce RTX 5070。关闭与开启按钮跟练各 3 轮，分别 3,000 帧、300 次点选，截图和选区一致，草稿未改变。以下为毫秒。

| 指标 | 关闭中位数 | 开启中位数 | 变化 | 关闭 P95 | 开启 P95 | 变化 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 帧间隔 | 0.3177 | 0.3195 | +0.57% | 0.5020 | 0.5034 | +0.28% |
| 点选事件处理 | 0.5478 | 0.4939 | −9.85% | 0.7526 | 0.7329 | −2.62% |
| 点选至重绘及事件处理 | 9.6919 | 10.5179 | +8.52% | 10.8127 | 11.8017 | +9.15% |

四项原定指标增幅均在 5% 以内。计入下一次重绘，中位数仍增加 0.83 毫秒，P95 增加 0.99 毫秒，均超过 5%。不能仅凭事件处理计时认定点选变快。原方块、绑定、按钮三课各切换工具 100 次，提示重绘 P95 依次为 12.87、14.70、10.11 毫秒。新增四课没有单独计时。

### 解压与自检

| 架构 | ZIP 字节 | 解压字节 | 文件数 | 启动自检 |
| --- | ---: | ---: | ---: | --- |
| x64 | 79,833,813 | 186,731,547 | 456 | 通过 |
| x86 | 99,718,166 | 228,954,654 | 631 | 通过 |

x64 比 M7 增加 45,898 字节，距十进制 200 MB 上限仍有 13,268,453 字节。x86 无此体积限制。核对 ZIP 和解压字节、程序架构及工具集，本机 beta.18 的 27 份 x64、18 份 x86 编译工具文件保持一致。未测独立 32 位系统、真人学习效果、真实地图和实际烘焙。未对外发布。

## 复测

使用相应架构的 Qt 和 MSVC 开发环境。配置 GAMS_LOCAL_TUTOR_MODEL=OFF、GAMS_VIEWPORT_LAB=OFF。以下示例为专项测试，完整回归筛选条件见[开发日志](../architecture/development.md)。

```powershell
$b = (Resolve-Path 'build_qa/assistant-m8-x64').Path
cmake --build $b --target gams gams_ui_tests gams_tests -j 5
$env:GAMS_ASSISTANT_QA = $b
& "$b/gams_ui_tests.exe" '--gtest_filter=WorkshopLessons.*:LessonFocus.*:AssistantQuestions.LocalizedExamplesResolveInAllFiveLanguages'
if (!(Test-Path -LiteralPath "$b/grid.map")) {
    python tests/fixtures/viewport_grid.py "$b/grid.map"
}
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$b/grid.map"
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantAcceptance.CardPaintAndMemory:AssistantAcceptance.VulkanComparison'
python -X utf8 tests/fixtures/assistant_metrics.py $b
```
