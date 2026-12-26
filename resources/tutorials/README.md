# MCP 教程检索数据

`entity_fields.zh-CN.json` 供桌面实体帮助使用。HLTools 的中英文 FGD 标签共用一份字段说明。添加标签时将英文小写键放在 `labels`，对应的中文小写键放在 `aliases`，位标志译名放在 `options`。使用 `EntityGuide.AllBundledPropertiesHaveChineseGuidanceAndCompatibleExamples` 检查所有内置定义和示例。

catalog.json 提供文章标题、主题和来源，reading.json 记录原文哈希、段落位置和摘录。MCP 服务使用这两个文件回答 read_tutorials 请求。离线正文的准备步骤见[检索服务说明](../../services/tutorials/README.md)。
