# AI Gateway、Map Tools 与 Inspector

P2 定义 Map Tools 的主机内接口，P5 才接入 Python Gateway。Qt 负责展示上下文、Diff 和确认；C++ 主机持有 MAP Core；Python 为 Codex、本地推理服务和云端服务实现统一的 provider 适配。每个 provider 声明模型名、上下文上限、结构化输出和取消能力，不支持工具调用时只返回建议文本。无可用模型时，确定性 Inspector 和手工编辑仍可用。

## 运行角色、数据出口与授权

Gateway 同时登记 provider 类型、执行位置、实际推理端点、输入模态和允许的工具。Vision 表示输入能力，Codex Agent 表示编排行为，两者的处理位置都要单独显示。一条调用链有多个接收方时，预检界面逐个列出。

| 角色 | 输入与任务 | 能力与数据边界 |
| --- | --- | --- |
| Codex Agent | 在限额内多轮读取已授权实体、分析引用并提出组合操作 | 每次工具调用通过 broker；每个返回结果在送给下一推理端前执行同一出口策略。代理程序运行在本机时仍须披露远端模型目的地 |
| Local LLM | 接收本机推理端点上的选区、字段和规则摘要 | 仅本机模式限定本机推理及网络出口；未能确认本机处理的代理端点按外部端点处置。故障只允许重试同一已准端点、取消或保留手工流程 |
| Cloud LLM | 远端模型解释诊断、生成候选键值或提案 | 显示服务、目的端点、模型及即将离机的字段；请求前按项目策略和本次授权裁剪载荷 |
| Vision Provider | 分析用户选中的预览截图、纹理缩略图或选区裁剪 | 显示本地/远端、实际图片、范围和尺寸；默认不附整屏、源 MAP 或原纹理包。远端图像单独获准，视觉结论保留推测标记 |

项目设置提供“仅本机”和“按请求外发”；默认仅本机。发送前可预览最终文本、工具结果与图片，取消字段、裁剪图像或取消整次请求。授权绑定接收端、模型、数据类别、选区和有效期；新增接收端、扩大范围或改变目的地须重新确认。队列中的未发请求在撤权后取消，已发送内容无法由本地撤回。只记时间、接收方、类别、大小和结果，界面可清理本地记录。凭据只在建立授权连接时使用，不进入模型上下文。

**本地失败后的网络动作数必须为零**（除用户主动重试原本机端点）。若用户选择云端，应另起请求，重新展示数据和目的地；旧请求与待发数据不自动转交。测试用本机假端点、模拟远端接收计数器和去标识的合成截图，覆盖拒绝、撤权、本地超时、端点重定向与扩大工具查询范围。验收检查外部请求数和实际载荷。

四类 provider 均无提交能力。工具输出止于只读结果或不可变提案；只有桌面展示主机生成的 Diff、取得用户确认并重验 revision 后，才能由 MAP Core 提交。数据外发授权和地图修改确认各自独立。

## Map Tools v1 契约草案

桌面为每次会话签发限定项目、文档、工具和有效期的调用凭据，进程外调用经本地代理校验。请求字段为 apiVersion、requestId、method、documentId、revision、params；响应回显 requestId，包含 result 或 error。读取返回实际 revision、游标和预算截断标记。所有写意图使用精确 ID、有序操作及前置条件。服务端按凭据派生调用者身份。模型可调用的 v1 方法如下。

| 方法 | 入参 | 出参 / 副作用 |
| --- | --- | --- |
| map.describe、entity.list | revision、过滤、cursor、limit | 版本、支持操作、ID 与只读摘要，固定在同一快照分页 |
| entity.get、entity.references | entityId，可选方向/角色 | orderedPairs、pairId、FGD 约束，或带候选与解析状态的边 |
| asset.lookup、qa.list | 资源相对名或类型；诊断来源、buildId/快照 | 搜索结果与来源指纹；已授权的诊断、位置及证据，不暴露任意文件读取 |
| map.propose | baseRevision、ops、目的说明；P2 定义的操作枚举 | 验证类型、数量、权限、引用和编码。返回 proposalId、diffDigest、规范化差异、警告和有效期。仅创建提案 |
| map.diff、map.discard | proposalId | 获取同一不可变 Diff，或放弃本人未确认提案 |

例：AI 准备调整某一传送目的地的高度。以下为示意请求，ID 和版本均为占位数据。

```json
{
  "apiVersion": "1.0",
  "requestId": "req-21",
  "method": "map.propose",
  "documentId": "doc-4",
  "revision": 17,
  "params": {
    "baseRevision": 17,
    "reason": "把检查点落点升高 8 个地图单位",
    "ops": [{
      "op": "SetValue", "entityId": "e-12", "pairId": "kv-3",
      "expected": "128 0 32", "value": "128 0 40"
    }]
  }
}
```

主机核对两处版本一致，返回结构化 before/after、受影响实体、引用变化与 diffDigest。UI 根据主机生成的数据渲染，模型说明只作旁注。确认绑定操作者会话、documentId、revision、proposalId、diffDigest 与一次性令牌。只有可信 Qt 控制器能发出 `commit(proposalId, approval, requestId)`。模型、Gateway、插件和预览器均没有该方法。文档锁内二次验证，成功响应 transactionId 与新 revision。相同调用者和 requestId 的相同请求返回原结果；同 ID 异载荷拒绝。撤销/重做由同一 UI 会话交给 MAP Core。

| 错误码 | 调用方处理 |
| --- | --- |
| INVALID_OP / INVALID_PARAMS | 展示失败操作索引、字段及约束；整组未应用 |
| REVISION_CONFLICT / PRECONDITION_FAILED | 读新快照、重新提案并展示新 Diff |
| PERMISSION_DENIED / EXPIRED | 清理挂起操作；权限或提案过期时不得沿用旧确认 |
| LIMIT_EXCEEDED / CANCELLED / PROVIDER_UNAVAILABLE | 返回已完成的只读查询或明确的失败；大批量先缩小选区，取消不提交 |

## 三种 AI 工作流

- **Entity Studio** 把描述拆成点实体、键值与显式引用；组合内使用局部 ID。先展示名称占用、缺少资源、拟增删数量，再审阅逐项 Diff。创建 trigger brush 等需要几何的请求，在 P7 前只可引用现有受支持的触发区或返回建议。
- **Inspector** 在本地运行规则，再把用户选中的诊断、上下文和允许发送的统计交给 provider 解释。AI 修复仍是 map.propose。重复检查以规则、来源哈希、位置和版本去重；模型输出不得改变原始规则、严重度和 build 状态。
- **Advisor** 根据模拟配置、起跳/落点、净空和轨迹解释 KZ 路线，给出可复查的坐标、路线段及假设。缺少轨迹时标明待试跳，作者可从建议直接开启对应视角。

## 诊断证据

诊断记录除规则、级别、定位和描述外，另存 evidenceKind、producerVersion、输入哈希/revision、profile、依据、适用范围及待验证项。旧 qa.json v1 原样读取，扩展证据作为关联视图。severity 衡量影响，evidenceKind 表示结论来源。

| 证据类型 | 规则与可展示结果 | 能影响什么 |
| --- | --- | --- |
| deterministic | 语法损坏、越界 BSP 引用、显式资源根内的查找结果；静态未匹配 target 只证明该快照缺少同名定义 | 确定性错误按原 QA 策略处理，动态来源给警告/未知 |
| estimate | 凸体净空、玩家 hull 接触、纹理尺寸、打包前 luxel 总量与矩形分布；有假设的图集装箱估算列算法版本与页尺寸 | 显示风险、证据与复核位置，runtime_measured=false。不能推导真实 AllocBlock 页数 |
| ai_hypothesis | 自定义实体可能依赖插件、可疑结构、KZ 转向或落点调整 | 显示模型、上下文、理由和不确定性；须经人工判断 |
| measured | 来自特定引擎、版本和配置的经授权实测记录，附输入指纹和采集方式 | 仅对该样本与配置标为实测；Godot 轨迹另标 simulation 来源 |

## 数据路径与故障

桌面先组装选区、引用和用户允许的日志字段，界面列出目标 provider 与发送范围。云端出口由用户选定，去除绝对路径、凭据与未选内容；本地模型失败不自动切云。Codex 适配按同一工具白名单运行，禁止继承可写工作树或通用 shell 能力。模型输入中的 MAP 文本、日志和 FGD 说明视为数据。返回的操作逐项校验，未知工具名、脚本和路径直接拒绝。支持取消、超时与有限重试；日志记录提供者、请求 ID、版本与提案摘要，默认不存提示词全文。P5 用模拟 provider 验证整个提案和拒绝流程；外部 provider 的可用性按实际测试单列。
