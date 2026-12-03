# P5.4 · 诊断解释与排查建议

P5.5 新增“为当前问题准备修复…”入口，打开独立的[单字段修复审阅](repair.md)。解释仍不直接修改地图，也不自动采用模型文字；修复需要新候选、主机检查和明确应用确认。应用后旧解释窗口关闭，回到刷新后的 Entity Studio。

## 使用

Entity Studio 选中实体，打开 **Inspect selection… → Explain findings…**。上方始终保留 Inspector 的原始级别、规则、稳定字段位置及诊断。下方的中文规则说明介绍问题含义和建议人工核对的步骤；这是离线帮助文本，不运行模型、不增加新诊断或修改地图。

双击问题或点击“定位当前字段”回到对应字段，重复键按 pairId 精确定位。导航前检查文档 ID、revision 和输入哈希；草稿已经变化时保留旧快照说明并拒绝把它当作当前定位。没有诊断时明确提示：这不代表已验证玩法或所有资源。

模型共享沿用 Broker 的选区预算。若选区超过模型共享预算但仍可被 Inspector 分析，窗口继续显示离线规则说明，模型共享保持禁用。

可选勾选本机模型，填写已存在服务的 URL、模型 ID 和问题。Ctrl 多选最多 16 条诊断，查看“发送预览”后授权共享，才可生成模型解释。修改选中的诊断、服务、模型、问题或切换本机模式会清除共享确认。请求开始后配置冻结，完成后可浏览问题及对应解释。重试需重新打开窗口。

只发送**选中的诊断及这些诊断对应的字段**，同一字段只发送一次。原始字段文本可能包含敏感数据，应检查发送预览；不会额外发送同实体其他字段、未选诊断、全部 MAP、资产根目录或 Broker 凭据。请求还包含版本、输入/FGD/资产指纹及任务说明。哈希可以关联同一输入，但不是提交权限。

本机服务可能保存或转发内容，应使用可信服务。取消只能终止等待，无法收回已发送数据。沿用 P5.3 的回环地址、无代理、拒绝重定向、响应配额和超时机制。[本机服务协议与边界](local_provider.md)

## 证据与解释分离

`ruleGuidance` 为本地诊断附上维护者编写的说明，标为 `rule_guidance`。它保留原始 finding，按规则给出保守的人工排查步骤。资源 Unavailable/Stale 等情况不等同于 Missing；缺少静态引用不代表运行时必定失败；多个目标可能合法。未知规则采用明确的通用提示，不猜测含义。

`explanationContext` 从冻结的 Inspector 和 Broker 字段投影中选取 1–16 个唯一 findingId，拒绝不存在的诊断和无法定位的字段。按主机顺序构造上下文，相同选区顺序不同仍得到相同 evidenceHash；版本、选中内容、FGD 或资产指纹改变会改变哈希。

本机模型只允许返回以下结构，每个选中 findingId 必须恰好出现一次：

```json
{
  "evidenceHash": "复制请求中的摘要",
  "items": [
    {"findingId": "请求中的诊断编号", "explanation": "解释", "nextCheck": "建议人工核对的步骤"}
  ]
}
```

每条 explanation 非空且最多 1024 UTF-16 字符；nextCheck 非空且最多 512。拒绝其他属性、重复/未知 ID、遗漏诊断、错误摘要、除换行/Tab 外的控制字符及写入操作格式。模型不能提交 severity、实体位置、规则、原始诊断或构建结果。主机按原始顺序关联原始 finding，并记录 endpoint/model/requestHash；统一标为 `ai_hypothesis`。**编号和摘要匹配只证明引用关系，不证明模型解释真实、合理或有用。**

模型文本仅用 QPlainTextEdit 显示，不解析 HTML、链接或命令；所有模型结果均醒目标为“未验证”。本窗口没有 Apply、自动修复或 MapDraft 写入调用。模型的描述不能改变 Inspector/BSP QA/Build History 结论。发送期间的草稿变化、撤权或过期会拒绝响应。失败、取消或服务不可用后，冻结的本地规则说明仍可阅读。

## 实现与验证

核心纯函数位于 `explanation.{h,cpp}`；LocalRun 新增 ExplainFindings 模式，复用现有传输限制，接收后仅进行只读版本核对和解释结构验证，不调用 map.propose。现有 Proposal 模式保持原流程。Qt 入口为 `ExplanationDialog`，Inspector 持有打开解释窗口的可信回调，返回导航仍经 Entity Studio 版本检查。

`tests/unit/explanation.cpp` 覆盖原始证据保留、隐藏未选字段、稳定顺序/摘要、选择预算、未知/重复 ID、结构和内容预算、来源标记。`tests/integration/local_provider.cpp` 新增 LocalExplanation 和 ExplanationDesktop，用本机假 HTTP 服务验证实际载荷、无授权不发送、错误响应、版本冲突、取消/超时、UI 共享失效、纯文本展示、失败保留本地说明及嵌套窗口定位重复键。

使用 `msvc2022-p54` 在 `build_qa/p54` 编译和回归。真实模型服务兼容性和生成质量未验证；这不是 KZ 路线 Advisor，也不包含轨迹、玩法推断、自动修复、配置持久化或报告导出。[P5.4 验收报告](../../docs/P5.4-report.md)
