# P5.6 · 多字段修复与应用后回查

当前实体工作台支持手填多个字段并整批应用。下文保留 P5.6 的实现与测试记录。

## 使用

在 Entity Studio 选中实体，打开 **Inspect selection… → Explain findings…**，按 Ctrl/Shift 选择 2–16 条问题，再点“为选中问题批量修复…”。窗口按不同字段列出原值和候选值；同一字段有多条问题时只填写一次。默认手填，也可单独配置本机模型、查看完整发送预览并确认共享。

点击“预览修复差异”后，所有选中规则都必须在候选快照中不再报告，且不能引入新的类型错误；否则整批拒绝，草稿不变。成功后审阅全部字段差异和修复前后检查，确认剩余警告，再点击“应用已审阅的修复”。这只创建一个内存事务，Undo 一次恢复整批，原 MAP 不覆盖。

应用后窗口保留，切换到“应用后回查”。这里对已提交的新 revision 重新运行 Inspector，显示目标规则仍报告的数量及当前诊断。点“完成并返回编辑器”或关闭窗口返回 Entity Studio，字段表和 Undo 更新。此时关闭窗口不会撤销已经应用的事务。

回查使用原会话冻结的 FGD/资产输入。草稿哈希改变可能使资产索引过期，资源诊断可重新出现；界面明确显示 Stale/未验证，不把预览结果当作新版本事实。回查失败也不会假称事务未应用，可回编辑器重新检查或 Undo。结果是应用当时的快照；后续编辑、Undo 或重新索引后应重新检查。

## 上下文与协议

`repairBatchContext` 接受 1–16 个不同 findingId（桌面批量入口要求 2–16）。沿用解释上下文的规范顺序、版本、规则与证据指纹，仅共享所选问题和对应字段。每个不同字段增加主机生成的 `fieldId = entityId:pairId`，并加入 `workflow: batch_repair_v1`，重新计算 evidenceHash。多个诊断指向同一字段时去重为一个候选值，但每条目标规则都独立检查。

RepairBatch 本机服务返回的 JSON 必须是：

```json
{
  "evidenceHash": "复制请求中的摘要",
  "reason": "候选理由（未验证）",
  "values": [
    {"fieldId": "复制请求中第一个字段编号", "value": "候选值"},
    {"fieldId": "复制请求中第二个字段编号", "value": "候选值"}
  ]
}
```

values 必须完整、唯一地覆盖上下文中的不同字段；顺序可变。缺失、额外、重复、未知字段、伪造摘要及额外属性均拒绝。reason 非空且最多 512 UTF-16 字符，每个 value 为字符串且最多 4096 字符。主机填入 entityId、pairId、expected、baseRevision，不执行模型提供的操作列表。保留原值也必须通过全部目标规则检查，不能把“无法判断”当作完成修复。

`Broker::bindRepairBatch` 是可信主机 API，无对应 JSON 工具。它按当前冻结证据重建并核对整个上下文，不能与单字段绑定混用或改绑目标。此后任何 map.propose 调用都必须精确覆盖这些字段，不能绕过控制器扩大范围。所有目标规则须在对应稳定 entityId/pairId 上消失；草稿预览、编码、类型、版本、摘要与警告确认沿用既有验证。

手填来源标为 `manual_batch_repair_proposal`；本机模型保留 `local_model_proposal` 及服务/模型/请求指纹。repairBatch 原始证据纳入 Diff 摘要。只有可信 UI 的 commitReviewed 可提交；提交后返回 postCheck（新 revision、inputHash、实际 evidence 和每个目标的 StillReported/NotReported），回查失败标为 Unavailable。提交成功与回查结果分别表达，回查不自动回滚。

本机模式沿用回环 HTTP、逐次授权、请求/响应预算、60 秒超时、取消、拒绝代理/重定向和失败撤权。只共享对应字段，不自动发送其他字段或诊断。解释窗口的授权、配置和模型文本不会自动转成修复授权。服务可能保存或转发数据，取消不能收回已发送内容。

## 验证与边界

`tests/unit/batch_repair.cpp` 验证多实体原子提交、一次 Undo、同字段多规则、精确范围、版本与警告，以及新 revision 导致资产证据过期。`tests/integration/local_provider.cpp` 的 LocalBatchRepair/BatchRepairDesktop 覆盖真实本机假 HTTP 传输、授权、无效响应、超时/取消、原生审阅和 Entity Studio 完整返回流程。

预设 `msvc2022-p56`，输出仅在 `build_qa/p56`，默认合成数据，Godot 关闭。规则不再报告只说明静态检查结果，不证明候选符合设计意图、资源真实存在或游戏正常运行。没有新增/删除实体、自动重建资源索引、自动循环修复或自动提交。真实模型兼容性、输出质量和游戏行为未验证。[P5.6 验收报告](../../docs/P5.6-report.md)
