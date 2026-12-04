# P5.8 · 点实体组合提案基础

当前实体工作台使用手填组合。下文记录 P5.8 的实现与测试。

P5.8 的离线基础与协议如下；P5.9 已增加[可选本机模型候选](point_model.md)，默认仍为手填。下文未接入模型的描述指 P5.8 历史范围。

## 使用

打开 MAP 后，在 Entity Studio 点击 **点实体组合…**。填写名称前缀，每行准备一个点实体：局部名称、classname、origin 坐标、可选 angles，以及可选 target 局部名称。最多 8 行，target 只指向本表的局部名称；留空不创建引用。

点“预览整批新增”，查看每个新增字段和“候选检查（未应用）”。主机为每行生成 `前缀_局部名称` 的 targetname，并把局部引用转换成这个实际名称。成功预览后锁定输入。勾选已审阅及未验证事项，再点“应用已审阅的组合”，整组才进入内存草稿。

应用后显示实际新 revision 的回查，点击“完成并返回编辑器”选择新实体。一次 Undo 撤销全部新增，Redo 可恢复同一实体/字段身份。原 MAP 不覆盖，保存继续使用 Save MAP copy。应用前取消不添加；应用后关闭窗口不会撤销。

可用两个无 FGD 的内置点类练习：第一行 `start / info_target / 0 0 0 / target=finish`，第二行 `finish / info_teleport_destination / 128 0 32`。这只演示名字和静态引用，不组成经过验证的传送或触发机制。

## 支持范围

默认离线手填，不调用模型、不联网。当前模型 Broker 的 SetValue 权限保持不变；点组合使用独立可信 Qt 会话 `PointPlan`，没有 JSON commit 工具，没有接入 LocalRun 或其他 provider。此阶段提供路线图中组合生成所需的原子预览/审阅基础，不能据此声称自然语言生成已实现。

支持内置 info_target、info_teleport_destination，以及当前导入 FGD 明确声明的 pointclass。FGD 若把内置类声明为 solidclass/baseclass，该类也不可选。不创建 worldspawn 或 brush，不修改/删除旧实体，不引用旧实体名称，不运行编译器或游戏。

界面提供 classname、origin、angles、target。主机内部协议另可接收 FGD 声明的额外字段，以及 target/master/killtarget 局部链接；没有任意 JSON 导入入口。未显式填写的 FGD 默认值不会自动写入。字段类型合法不等于符合模组玩法，缺少必需玩法字段也可能无法由当前 FGD 规则识别。

## 检查与原子性

- 前缀与局部名称为 1–32 位 ASCII 字母、数字和下划线，首位不得为数字；局部 ID 唯一。生成名称按大小写折叠与已有定义、已有引用及本批名称比较。旧的未匹配引用也占用名字，避免新增定义意外接通旧实体。此检查保守于区分大小写的命名行为，仅涵盖当前识别的静态字段。
- 所有实体必须显式提供唯一 classname 和 origin；origin/angles 为三个有限数值。字段键唯一且为小写，原始 targetname/引用字段被拒绝，引用只能通过局部 links。未知类、未声明额外字段、未知链接目标、额外结构/操作属性均拒绝。
- 主机预算：1–8 个实体，每个最终至多 32 个字段（含生成名称和链接），字段键最多 256、值最多 4096 UTF-16 字符，理由非空且最多 512；计划 compact JSON 最多 32 KiB，提案最多 128 KiB。源 MAP 最多 16 MiB、9992 个已有实体。
- MAP Core `previewPoints` 在临时草稿上复用既有 createPoint 语法/编码检查，保留已有稳定 ID 和原文字节。任一实体失败，原草稿和 ID 分配均不改变。`createPoints` 重新验证整个批次后只发布一次历史事务；预览、失败和取消不通知原草稿历史回调。
- 临时候选使用独立文档身份、预期下一 revision 和未来稳定 ID。Inspector 检查新增实体；类型 ERROR 拒绝。成功只说明可形成这个点实体组合及已识别的静态关系，不证明资源、碰撞或玩法。所有组合均要求独立勾选确认。
- 会话绑定 documentId/revision/SHA256，默认 120 秒有效期；只生成一个不可变提案，主机 Diff 摘要覆盖新增字段和检查结果。提交前重验快照、摘要及候选字节。变更草稿、撤权、过期和重复提交均拒绝。失败需要重新打开窗口时会提示。

应用后重新检查真实草稿的新增实体，结果绑定真实 documentId/revision/哈希。旧资产索引通常因新 MAP 哈希变为 Stale；不会自动刷新索引。回查不可用也明确标为已应用，不假称回滚。预览和回查均不修改旧 QA/Build History。

## 内部计划示例

```json
{
  "prefix": "group",
  "reason": "显式点实体组合",
  "entities": [
    {
      "localId": "a",
      "fields": [{"key": "classname", "value": "info_target"}, {"key": "origin", "value": "0 0 0"}],
      "links": [{"key": "target", "to": "b"}]
    },
    {
      "localId": "b",
      "fields": [{"key": "classname", "value": "info_teleport_destination"}, {"key": "origin", "value": "128 0 32"}],
      "links": []
    }
  ]
}
```

主机产生 group_a/group_b、实际 entityId/pairId、before=null 的逐字段 Diff、前后哈希和候选检查。字段和原因是纯文本。现有修复历史仅记录修复，点组合不混入该列表；全局 Review changes 与 Undo/Redo 继续可用。

## 验证与未验证

`tests/unit/point_plan.cpp` 覆盖原子批次、ID/历史通知、编码/边界、名称占用、局部引用、FGD/资源、范围预算、过期和旧版本。`tests/integration/point_plan.cpp` 覆盖原生桌面预览/取消/确认/回查，以及返回 Entity Studio 后整批 Undo/Redo、源 MAP 哈希保护。

使用 `msvc2022-p58`、独立 `build_qa/p58`，仅合成数据且关闭 Godot。没有真实模型组合生成、实际模组行为、碰撞/KZ、游戏/HLDS 或新编译器验证，也没有持续存储组合提案。[P5.8 验收报告](../../docs/P5.8-report.md)
