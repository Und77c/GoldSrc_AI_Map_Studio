# MCP 教程查询

MCP 客户端调用 read_tutorials 时，服务按问题从文章索引中选出至多三篇相关资料，返回出处、摘要、段落号和正文哈希。服务优先读取哈希匹配的本机正文；缺少正文时返回索引中的摘录。桌面“帮助”菜单提供 The303 和 TWHL 的网站入口。

## 本机原文与离线复现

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
