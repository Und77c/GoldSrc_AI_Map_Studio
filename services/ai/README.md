# P5.1–P5.9 · Map Tools、诊断解释与修复审阅

ChatGPT 账号方式由本机 Codex App Server 经 stdio 完成浏览器登录和模型请求。GAMS 使用单独的 Codex 账号目录，临时只读会话接收同一份地图上下文，返回结果沿用几何方案校验和撤销流程。账号资格与模型额度由 OpenAI 管理。[官方协议](https://developers.openai.com/codex/app-server/)

桌面助手主对话框的 API Key 问答与构建通过 `LocalRun` 使用 Chat Completions。模型返回一个 JSON 操作，编辑器检查类型、范围以及当前草稿与选区，再显示参数供应用。创建走 MapDraft 的基础几何生成器，改斜坡走 BrushReshape 的凸体裁切。两条路径都使用草稿原有的撤销栈。合成 HTTPS 回归位于 `tests/integration/local_provider.cpp` 的 `AssistantBuild` 用例。

已有 P5 提案窗口新增可选 HTTPS Chat Completions 接口，支持当次输入 Bearer API Key。该入口沿用选区上下文、共享确认、主机校验、差异审阅和 Undo。诊断解释、修复和点实体组合仍使用各自原有的本机服务协议。[HTTPS 接口与验证记录](../../docs/ai-proposal-api.md)

「测试连接」可在填写任务前独立验证 HTTPS 地址、模型 ID 和密钥。测试复用正式请求的传输与回复解析，只发送固定 JSON 探测消息，不获取草稿或提案权限。

测试成功后点击「保存配置」，桌面端会将地址、模型和 Key 作为一份记录，用 Windows 用户级 DPAPI 加密后写入应用设置。再次打开「AI 建议」会恢复已保存的接口。任务和本次共享授权仅属于当前窗口。

HTTPS 模式的「配置列表」按名称显示多套接口。选择后仅解密该套记录并填入地址、模型和 Key。新配置使用独立 ID，旧版单配置直接列为「默认配置」。上次选中的 ID 随用户设置保存，切换会重置共享确认和测试状态。「清除配置」只删除选中记录，删完最后一套后再打开会回到离线模式。

## P5.9 扩展

点实体组合窗口增加可选本机模型模式。完整请求预览与独立共享确认后，模型只返回绑定上下文的组合候选；主机固定前缀、检查名称/字段/局部引用、生成不可变差异，审阅确认后才原子提交并回查。复用有界回环传输，取消/失败撤权，不自动重试或转交服务。既有 SetValue Broker 权限保持原范围。[使用与模型协议](point_model.md) · [P5.9 验收报告](../../docs/P5.9-report.md)

## P5.8 扩展

新增独立的离线“点实体组合…”入口，支持 1–8 个点实体、主机命名和局部引用、名称占用检查、不可变逐字段预览、整批提交/Undo 和应用后回查。现有模型 Broker 仍只允许 SetValue；本阶段没有自然语言生成或新增 provider 权限。[组合使用与协议](point_plan.md) · [P5.8 验收报告](../../docs/P5.8-report.md)

## P5.7 扩展

Entity Studio 新增“修复记录…”，保留当前文档会话最近 32 次成功修复。可查看字段差异、来源和提交后回查，区分历史记录与当前 revision；完整预览后显式导出新 JSON，不覆盖已有文件。单字段修复也在提交后回查，Undo 不改写历史，重新打开文档会清空会话记录。[使用、导出格式与范围](repair_history.md) · [P5.7 验收报告](../../docs/P5.7-report.md)

## P5.6 扩展

解释窗口支持选择 2–16 条诊断，按不同字段填写或请求候选值。主机要求精确覆盖全部目标字段且所有目标规则在候选中消失，否则整批拒绝；审阅后一次提交、一次 Undo。应用后对新 revision 回查，显示实际诊断和可能过期的资产索引，窗口保留结果直到返回编辑器。[批量协议与回查范围](batch_repair.md) · [P5.6 验收报告](../../docs/P5.6-report.md)

## P5.5 扩展

诊断解释窗口可为当前问题打开独立的单字段修复审阅：默认手填，或经新一次共享确认后由本机模型提出候选值。主机绑定诊断、字段和快照，拒绝跨字段操作、类型错误及原规则仍报告的候选；显示 Diff 和剩余警告，明确确认后才应用，可 Undo。解释文本不直接转成操作。[单诊断修复协议与范围](repair.md) · [P5.5 验收报告](../../docs/P5.5-report.md)

## P5.4 扩展

Inspector 的 **Explain findings…** 提供离线中文规则说明、人工排查步骤和稳定字段定位。可选本机模型只解释用户选中的 1–16 条诊断及对应字段；返回文本须引用原始 findingId 和 evidenceHash，标为未验证，原始严重度、规则及构建结论保持不变。此窗口只有解释和导航，没有提交或修复入口。传输沿用 P5.3，默认测试仍用合成数据和本机模拟服务。[操作与证据边界](explanation.md) · [P5.4 验收报告](../../docs/P5.4-report.md)

## P5.3 扩展

AI proposal 窗口现在可选择显式配置的本机模型服务。默认保持离线演示；本机模式提供任务输入、完整请求预览和独立共享确认。模型只能提出既有选区字段替换，仍经 Broker/Inspector 检查、人工审阅和可撤销提交。新增服务来源及请求指纹。配置不持久化，未下载或启动模型，本轮仅用合成本机假端点验收。[操作、协议和边界](local_provider.md) · [P5.3 验收报告](../../docs/P5.3-report.md)

以下 P5.1/P5.2 内容为历史范围；本机 HTTP 适配器现已实现，真实服务兼容性和模型质量仍未验证，Cloud/Codex/Vision 未接入。

## P5.2 扩展

主机现在提供本地 Inspector 证据及提案语义检查。[规则、证据来源与边界](../inspector/README.md)。Entity Studio 的 **Inspect selection…** 可以查看并定位诊断；AI proposal 的 Shared local checks 在生成前显示可查询证据，Proposal checks 显示提案前后变化。新增字段类型错误拒绝提案，剩余错误、警告和未验证项需要单独勾选确认。`commitReviewed` 的第三个参数只供可信 UI 传入，provider 无此权限。

新增只读工具如下。仍使用当前会话的 documentId/revision/capability；每页 limit 为 1–16，cursor 为非负整数。结果含 items、nextCursor、truncated 和输入/规则证据指纹。

| 方法 | params | 授权范围 |
| --- | --- | --- |
| entity.references | entityId、direction（incoming/outgoing/both）、cursor、limit | 选中实体；选区外关联只返回 OutsideSelection 状态 |
| asset.lookup | name、cursor、limit | 基准选区已有资源字段的名称；路径遍历和任意文件查询拒绝 |
| qa.list | cursor、limit | 本次 Inspector 的选区诊断，不读取历史 BSP QA 文件 |

entity.get 另提供选中字段的 FGD 类型和有界 choices 摘要。标为 truncated 的 choices 只用于说明，主机验证仍使用完整冻结 FGD。新查询不启用磁盘扫描或网络连接。P5.2 预设为 `msvc2022-p52`，使用独立 `build_qa/p52`。

以下为 P5.1 基础行为；末尾的后续清单记录当时范围，引用/资源查询及部分 FGD 语义检查现已由 P5.2 补齐，实体创建/删除和真实 provider 仍未实现。

这是 P5 的第一个交付：确定性的 Python 模拟助手，通过标准输入/输出请求 C++ 主机读取选区并创建不可变提案。它没有 AI 模型、网络客户端、自然语言理解或自动提交能力。真实 Codex、Local LLM、Cloud LLM、Vision 适配器尚未实现。

## 操作

在 Entity Studio 打开 MAP，选择有且仅有一个合法 `origin` 的实体，点 **AI proposal (offline)…**。先检查 **Shared selection**，设置 Z 偏移，再点 **Generate offline proposal**。主机产生逐字段 Before/After 表；点击 **Apply reviewed changes to draft** 才提交一个可撤销事务。Cancel、关闭窗口、过期、源草稿 revision 改变或助手失败均不提交。原 MAP 只读，保存仍使用已有的 Save MAP copy。

可打开 `tests/fixtures/ai/proposal.map`，选择 `info_teleport_destination`。偏移 +8 会提出 `128 0 32 → 128 0 40`。这是坐标操作演示；是否适合游戏玩法、是否碰撞或落入危险位置未判定。

## 主机接口与边界

`Broker` 只在所属 GUI 线程使用，绑定一个 MapDraft 的 documentId、revision、当前哈希、选区、随机 capability 和单调计时有效期。默认有效期两分钟。调用方不能提供任意路径、扩大实体范围或调用 shell。JSON 中没有 commit 方法；只有可信 Qt 控制器可在展示主机 Diff 后调用 `commitReviewed(proposalId, diffDigest)`，提交时重新核对版本、哈希和实际预览结果。

请求字段为 `apiVersion: "1.0"`、`requestId`、`method`、`documentId`、`revision`、`capability`、`params`。**revision 和 pairId 使用规范化十进制字符串**，避免 JSON 浮点丢失大整数身份；entityId、cursor 和 limit 为非负整数。所有未支持字段和方法均拒绝。响应包含 requestId 及 result 或 error。

| 方法 | params | 结果 |
| --- | --- | --- |
| map.describe | `{}` | 选区计数、版本和支持操作 |
| entity.list | cursor、limit（1–16） | 同一选区快照的实体 ID、nextCursor、truncated |
| entity.get | entityId | 有序键值及稳定 pairId；不含文件路径、brush 原文和未选实体 |
| map.propose | baseRevision、reason、ops | proposalId、diffDigest、主机逐字段 Diff、前后哈希和警告 |
| map.diff / map.discard | proposalId | 本会话提案或丢弃结果 |

P5.1 仅支持 `SetValue`，每项必须带 entityId、pairId、expected 和 value。键名从主机现有字段取得，重复键按 pairId 区分。MapDraft::preview 在保留稳定 ID 的临时副本上复用完整事务校验；任一操作无效，整组失败。模型理由只作旁注，主机 Diff 才是审阅对象。相同 requestId 和相同载荷重试返回同一响应，异载荷拒绝；失效授权不能通过重放重新生效。

每会话最多 16 个实体，每实体 128 个字段，完整选区 JSON 32 KiB；字段键长 256、值长 4096。每批最多 64 个操作，最多 8 个提案、64 个已处理请求；单帧 64 KiB、进程会话各方向累计 256 KiB、32 个助手消息。默认进程超时 5 秒，可取消；错误后撤销会话及所有挂起提案，没有重试或外部服务回退。

## 进程与依赖

CMake 查找本机 Python 3.9+，构建时记录其绝对路径。将内置脚本复制到 Release/ai；运行时以 Python `-I -S` 启动，清除继承环境，只保留 Windows 与临时目录必要字段，使用独立临时工作目录。助手只收到选中实体 ID、版本、会话凭据和 Z 偏移，字段通过受限 entity.get 获取。UI 在生成前展示可读取的全部字段。

这是**固定内置脚本的隔离执行配置，不是操作系统安全沙箱**。本轮未开放任意第三方 provider、Python 包或用户脚本。退出码异常、截断/超大消息、伪造提案、未知工具、超时及取消都会丢弃结果。仅在正常退出后允许审阅；助手提前说完成却崩溃也不能提交。

## 验证与后续

`tests/unit/ai_broker.cpp` 验证身份、选区、预算、原子性、Diff、重放、撤权、过期、旧 revision、传统编码及撤销后的稳定 ID。`tests/integration/ai_proposal.cpp` 启动实际 Python 子进程，覆盖成功、失败、越权、损坏响应、超时、取消与 Qt 审阅/Undo。`tests/integration/offline_audit.py` 用 Python audit hook 检查模拟成功/本地失败路径的 socket 与子进程事件，MAP 字段中的代码文本不会执行；它不替代 OS 网络抓包或第三方程序沙箱验证。

按 `msvc2022-p51` 配置、构建和测试，输出只在 `build_qa/p51`。新预设关闭 Godot，本轮使用合成数据。真实模型连接、图片出口、entity.references、asset.lookup、qa.list、新增/删除实体操作、FGD/资源/玩法语义检查和完整 Inspector/Advisor 属于后续 P5 子阶段，不能据本轮推断已通过验收。

GAMS 启动账号专用 Codex 进程时启用 features.respect_system_proxy。聊天面板根据当前 threadId 和 turnId 显示连接重试次数，并区分网络失败、访问权限及限流。

对话模型选择器通过 Codex App Server 的 model/list 读取可见模型并处理分页。选择后将模型标识传给 thread/start，选择账号默认时省略该字段。API Key 连接将当前对话的选择写入 Chat Completions 的 model。

两种连接均支持 compose。parts 提供 1–48 个独立形状及世界坐标，points 可包含出生点和灯光。编辑器检查坐标、固体数量及出生点净空，按发送时选定的方式预览或应用。

账号和 API Key 两种对话共用结构创建指令。create 中的 house 和 arched_bridge 分别生成带门洞的平顶房和分段拱形桥面。无位置参数时提示模型使用默认尺寸，在选中固体顶面居中放置，空选区使用世界原点。参数和整组固体通过校验后才可应用。
