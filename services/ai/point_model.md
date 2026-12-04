# P5.9 · 本机模型点实体组合

本文记录 P5.9 的模型候选流程。当前实体工作台提供手填组合，详见[实体审阅](README.md)。

## 使用

打开 MAP → Entity Studio → **点实体组合…**。默认手填流程保持可用。勾选“可选：用本机模型生成组合候选”，填写可信本机服务、模型名、任务和名称前缀。应用不会安装、启动或探测模型。

“发送预览”显示完整请求 JSON。下面显示目标地址、模型和字节数。修改地址、模型、任务或前缀会清除同意状态；勾选共享确认后才能请求。只支持 `http://127.0.0.1:端口/v1/chat/completions` 或 `http://[::1]:端口/v1/chat/completions`，不接受主机名、远程地址、重定向或系统代理。本机服务仍可能自行保存或转发内容。

模型返回后，主机验证整批候选，显示新增字段和候选检查，锁定输入。模型理由是未验证文本。独立勾选“已审阅”后才能应用。应用后回查真实新 revision；返回编辑器选中新实体，一次 Undo/Redo 操作整组。原 MAP 不覆盖。

无效回复、超时、关闭或取消不会添加实体。失败后重新打开窗口，可再次选择本机服务或手填，不会自动改用其他模型。会话自打开起有效 120 秒，传输最多 60 秒；超时会话需重新打开。

## 发送范围

用户消息恰为 `instruction` 和 `context`。后者包含 workflow、documentId、revision、输入 SHA256、前缀、可用点类及额外字段的 key/type/ambiguous/choices、公共字段和局部链接键、预算、范围说明及 contextHash。

不自动发送现有 MAP 字段值、注释、已占用名称列表、几何、资产索引、文件路径或手填表格。FGD 仅投影字段约束，不发送说明、默认值、选项标签或引用字段。公共 origin/angles 的附加 FGD 约束未投影，最终仍按冻结的完整 FGD 检查，模型候选可能被拒绝。用户自行写入任务的信息会随任务发送。

上下文最多 128 个点类，每类最多 128 个 FGD 字段，每字段最多 128 个选项；类约束 JSON 总量最多 28 KiB。超限时不截断后发送，提示改用手填或减少导入的 FGD。上下文摘要绑定前缀、类约束和草稿身份/版本/哈希。发送前重新比对，回复后再次检查原草稿是否有效。

## 模型回复

OpenAI-compatible 非流式 chat completion：单个 choice、finish_reason=stop、assistant 字符串 content，不接受工具调用、函数调用或拒答对象。HTTP 响应上限 64 KiB。content 必须为以下 JSON 对象，没有其他属性：

```json
{
  "contextHash": "原样复制 context.contextHash",
  "reason": "模型的候选理由，尚未验证",
  "entities": [
    {
      "localId": "start",
      "fields": [
        {"key": "classname", "value": "info_target"},
        {"key": "origin", "value": "0 0 0"}
      ],
      "links": []
    }
  ]
}
```

模型不返回 prefix、entityId、pairId、ops、brushes 或 commit。主机使用已经授权的前缀生成 targetname；局部 links 只允许 target/master/killtarget 指向本批 localId。继承 [PointPlan](point_plan.md) 的 1–8 实体、32 字段、32 KiB 计划、重名/旧悬空引用占用、类与字段约束及原子事务规则。任何一项无效，整批拒绝。

提案来源为 `local_model_point_plan`，保存服务地址、模型名、请求 SHA256、modelContextHash，均参与主机 Diff 摘要。模型 JSON 无提交入口；原 SetValue Broker 无新增实体权限。成功生成不修改 revision，只有可信 UI 调用 commitReviewed 并确认准确提案和摘要才会添加。

## 测试与边界

新增单测 `tests/unit/point_model.cpp`；本机模拟服务与桌面闭环测试在 `tests/integration/local_provider.cpp`，并完整回归原手填、修复、解释和既有提案。测试只连接临时 loopback 假端点，不连接默认端口或真实模型，不写真实地图。

构建预设 `msvc2022-p59`，独立 `build_qa/p59`。本阶段验证的是请求、拒绝、人工审阅和可撤销提交链路。真实模型质量及服务兼容性、资源可用性、碰撞、触发行为和玩法未验证；静态名称引用不证明形成了可玩的机关。没有 brush 生成、游戏/HLDS/Godot 启动、模型下载或 GoldSrc 编译器替换。组合提案仅在本窗口会话内存在。[验收结果](../../docs/P5.9-report.md)
