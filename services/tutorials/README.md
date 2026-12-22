# MCP 教程查询

## 本地化的技术名称

`catalog.json` 中的专题标题可以描述一个小练习，资料目录中的译名应保留原文的完整主题和署名。检索使用的原始标题、URL 和原文哈希单独保留。门控示例保留 `master`，编译报错保留 `LEAK in hull` 和 `Mixed face contents`，实体指南中的字段使用 FGD 原名。执行 `gams_tests --gtest_filter=TutorialReading.*` 检查五种语言的步骤。

MCP 客户端调用 read_tutorials 时，服务按问题从文章索引中选出至多三篇相关资料，返回出处、摘要、段落号和正文哈希。服务优先读取哈希匹配的本机正文；缺少正文时返回索引中的摘录。桌面“帮助”菜单提供 The303 和 TWHL 的网站入口。

中文检索忽略“三种”“几种”等表示数量的双字词，避免单凭数量匹配无关文章。问题中的实体、制图主题和完整短语仍参与检索。可运行 `gams_tests.exe --gtest_filter=TutorialReading.*` 复测无关提问和带有数量的制图问题。

M30 在正文匹配和规划建议之前检查问题。单问旅行计划、下周菜单等日常安排时，即使已选中实体也不推荐制图教程。明确提到地图或游戏界面时仍会检索，例如「海岛旅行主题地图」和「游戏主菜单怎么改」。相关用例见 [EverydayPlansDoNotRecommendMappingTutorials](../../tests/unit/tutorial_reading.cpp)。

## M23 专题与诊断

制图专题直接使用 `catalog.json` 的 33 组多语种步骤。`sourceDigest` 通过 URL 从 `reading.json` 查原文 SHA-256，界面显示前 12 位。版本标识指向编写教程时的来源，不能据此判断用户电脑上有全文。打开专题不加载全文库。其他问题仍可通过 `study` 在后台检索。

`troubleshooting.cpp` 区分用户提问和报告。前者识别术语和特定组合，例如「双开关」和「延迟触发」。后者优先使用检查规则，只有通用 `compiler.output` 才在前 320 个字符中按诊断行开头识别已知报错。未知描述、实体名和任意路径都不能充当报告的分类指令。分类只影响助手说明，不更改编译状态与课程判定。

运行 `gams_tests.exe --gtest_filter=TutorialReading.*` 和 `gams_ui_tests.exe --gtest_filter=AssistantEvidence.M23*:AssistantQuestions.M23*:AssistantQuestions.LocalizedExamplesResolveInAllFiveLanguages`。参见 [M23 的来源与边界](../../docs/qa/assistant-m23.md)。

## 本机原文与离线复现

桌面端「THE303 与 TWHL 教程」复用 `catalog.json` 的来源、中文步骤和关键词，以文章 id 关联 [lessons.zh-CN.json](../../resources/tutorials/lessons.zh-CN.json) 的 23 组练习、自测和答题说明。`correct` 从 0 开始计数，`operations` 对应基础操作标题。练习与示意图由 GAMS 提供，不要求读者安装原文缓存。界面显示 `reading.json` 的 SHA-256 前缀，不代表读者机器上的正文已校验。课程测试和本轮原文核对见[测试记录](../../docs/qa/tutorial-lessons-1220.md)。

- Windows 正文目录为 `%LOCALAPPDATA%/GAMS/tutorial-reading/v1`。已有 J.A.C.K. 教程缓存的电脑可用下面的命令准备或校验本机正文。这项工作不需要下载、插图包、模型或游戏。重开程序后载入新缓存。

```powershell
python resources/tutorials/prepare_reading.py --twhl-cache "<含 articles.json 和 Markdown 的目录>" --the303-cache "<含 THE303 来源 JSON 的目录>" --destination "$env:LOCALAPPDATA/GAMS/tutorial-reading/v1"
```

维护新版本时，可另加 `--index resources/tutorials/reading.json` 重建索引并复测。普通安装不使用该参数，来源版本不匹配会在写文件前报告错误。每篇正文按内容哈希命名并原子写入，不需要清理其他版本。教程原文用于阅读，不作为执行指令。

其余五个来源的十个页面可从已保存的 HTML 导入。在同一目录将每个页面保存为 `<指南 id>.html`，对应的 id、URL 和站点在 `catalog.json` 的 `articles` 数组中。导入工具使用 Python 的 beautifulsoup4，应用运行时不依赖它。导入前保留网页原始 HTML，以便重复核对段落和摘要。

```powershell
python resources/tutorials/prepare_web_reading.py --html "<保存十个 HTML 的目录>" --destination "$env:LOCALAPPDATA/GAMS/tutorial-reading/v1"
```

Sven Co-op 的条目在目录里随时可搜。自动建议在问题指明 Sven Co-op 或涉及其专用检查点等线索时才使用这些条目。查询掉帧时，Tommy14 的指南提供可重复的视角和计数比较，实际帧率由测试地图和设备决定。
