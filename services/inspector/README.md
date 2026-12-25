# P5.2 · 本地 Inspector 与提案语义检查

## 桌面端的检查输入

从检查窗口进入诊断解释时，直接传递这一轮的 `Evidence`。定位和发起修复前仍核对文档标识、修订号及内容摘要。只读说明无需创建修复会话，进入修复流程后再次检查。

`Inputs::capture` 统一读取当前 FGD 和可用的资源快照。没有快照时保留未确认状态。选区检查将需核对项排在前面，同级保持原顺序。完整报告保留定位信息，问答只摘要前五条。

`gams_inspector` 是只读、确定性的规则模块。它分析当前 MAP 草稿，使用已加载 FGD 和主机显式提供的 Asset Manager 索引快照；**不访问文件系统、不调用模型、不扫描资源目录，也不修改 BSP QA 或构建结论**。

## 使用

在 Entity Studio 打开 MAP，选中实体，点击 **Inspect selection…**。Findings 列出规则、级别和精确的 entityId / pairId；双击任意诊断、引用或资源行可回到源字段，重复键按稳定 pairId 定位。References 显示静态引用，Assets 显示上一次匹配的资源索引结果。

可打开 `tests/fixtures/ai/inspector.map`，再 Import FGD 导入同目录的 `inspector.fgd`。选择 `inspection_probe` 检查无效 count、缺失静态 target、选区外的 master 候选及未验证资源。Ctrl 多选两个 `checkpoint` 实体后，master 的可见候选会显示为 Multiple。

需要资源结果时，在同一工程的 Asset Manager 完成 Refresh，再返回 Entity Studio 检查。没有快照、正在刷新、来源 MAP 不同、旧草稿哈希或历史构建索引均不能充当当前有效证据。资源检查不触发隐式磁盘扫描。

## 规则与证据

| 规则 | 含义 |
| --- | --- |
| field.origin | 没有 FGD 字段定义时，内置检查 origin 是三个有限数值 |
| field.fgd | 已加载、无冲突 FGD 的 integer/float/angle/vector/origin/choices/flags 字段检查；冲突定义及未列出的 flag 位仅警告 |
| field.class | 加载 FGD 后仍未声明的 classname，字段语义未验证 |
| reference.missing | 本份已解析 MAP 中未找到同名静态定义，不证明运行时目标不存在 |
| reference.multiple | 多个可见静态定义，可能合法，交由作者判断 |
| reference.scope | 存在选区外关联，只告知状态，不暴露其 ID、字段或数量 |
| reference.outside_impact | 提案修改名称定义可能影响选区外引用；不展示这些实体的数据 |
| asset.missing / asset.conflict / asset.invalid | 匹配的冻结资源索引中的缺失、冲突或无效项；不保证当前磁盘内容 |
| asset.unverified | 没有可用证据、索引过期、历史索引、新名称未索引或动态加载；不冒充 Missing |

结果含 producerVersion、evidenceKind、documentId、revision、MAP SHA256、选中字段的 FGD 语义指纹、资源状态及裁剪后资源指纹。findingId 结合规则、稳定字段、当前值与这些证据生成；同一输入可重复查询，FGD 或资产内容改变会改变关联指纹。所有结论为 `deterministic` 静态检查，没有玩法或运行时实测结论。

引用在整个已解析 MAP 中匹配，但只返回选区内位置。`OutsideSelection` 不返回隐藏候选数；`Dynamic` 不做静态候选推断。空名称不形成引用。当前引用角色复用 EntityIndex 的规则和 FGD target_source / target_destination。

资源只覆盖选中实体的 model、env_beam/env_laser.texture、env_shooter.shootmodel 及 FGD studio/sprite 字段。不包括刷面纹理、WAD 声明或完整侧车依赖闭包。输出保留候选顺序、哈希及 WAD 成员号，剔除磁盘路径、搜索根、源索引位置字符串及原始错误文本。内部 `*N` 只检查名称形式，不验证 BSP 子模型范围。运行时加载仍未知。

## P5 提案检查

Broker 在会话开始冻结 FGD 与资源证据。`map.propose` 完成原有语法/编码检查后，对临时候选草稿再次运行 Inspector，并生成 `semantic.before`、`semantic.after`、引用变化与指纹；这些内容纳入 diffDigest。

新引入的 typed-field ERROR 拒绝整个提案，原草稿不变。既有未修改的 ERROR 不阻止其他字段的修复，但仍显示并要求确认；警告及未验证项不能由 provider 自行消除。审阅窗口新增 **Shared local checks** 和 **Proposal checks**。有待确认项时，作者必须勾选 **I reviewed the warnings…** 后才能应用。可信 `commitReviewed` 同样检查确认标志，JSON 工具没有提交或确认方法。

候选草稿沿用基准资源快照，只能查看基准选区已有名称的证据。新 model 值显示 Unindexed，需要下一轮刷新索引，不会借此查询未授权资源。修改名称定义时，即使受影响引用都在选区外，也会生成影响警告。没有确认、取消、旧 revision 或摘要不匹配时不会提交。

## 范围与预算

每次最多 16 个选中实体、每个 128 个字段；Inspector 文档上限 16 MiB、10,000 实体、50,000 字段，跨引用最多检查 100,000 条关系。最多 512 条诊断、256 个引用字段、256 个资源字段、单引用最多返回 32 个位置、资源最多 16 个候选，超出的候选明确标记 truncated。结果 JSON 上限 256 KiB，FGD 选项累计文本预算 1 MiB。超预算返回错误，不输出假装完整的成功结果。

这是 P5.2 的选区静态 Inspector，不是完整地图验收器。BSP 历史 QA 关联、地图几何/净空检查、资源实时校验、真实模型、外发授权、Inspector 自然语言解释和 Advisor 尚待后续实现。真实客户端、真实地图及极限规模性能本轮未验证。
