# P5.3 · 本机模型提案适配器

本文记录旧版内置模型接口。当前连接方式见 [MCP 服务](../mcp/README.md)。

P5.4 在同一传输层增加只读 ExplainFindings 模式。以下 `reason/ops` 契约仍用于提案模式；诊断解释使用独立的裁剪载荷和返回结构，详见[诊断解释](explanation.md)。

P5.5 增加 RepairFinding 模式，仅接受一个诊断对应字段的候选新值，由主机构造受限提案并检查目标规则，详见[单字段修复](repair.md)。它不复用解释请求的共享授权。

## 使用

Entity Studio 选择实体后打开 **AI proposal…**。默认仍是 Offline demo。切换 **Local model · loopback HTTP**，填写已有本机服务的完整 URL、服务内的模型 ID 和任务。应用不安装模型、不启动服务、不扫描端口或查询模型列表。配置只保留在当前窗口，不写入工程或设置文件。

先查看 Shared selection、Shared local checks 和 **Request preview**。预览包含实际发送 JSON 的全部字段（仅排版不同），下方显示目标地址、模型、UTF-8 请求字节数及 SHA256。勾选共享确认后才可点击 Generate local proposal。修改地址、模型、任务或切换 provider 都会清除确认。开始后冻结输入；取消或关闭窗口中止等待。已经发送的内容无法收回，本机服务可能自行保存或转发数据，应由用户选择可信服务。

返回结果仍须查看主机生成的逐字段 Diff 和 Proposal checks。共享确认不代表应用修改；有诊断警告时还需要独立确认。Apply 是唯一应用入口，保持单事务 Undo 和另存副本流程。模型说明以纯文本标为未验证，不代替主机检查。

## 支持的协议子集

URL 只接受 `http://127.0.0.1:端口/v1/chat/completions` 或 `http://[::1]:端口/v1/chat/completions`，端口 1–65535。拒绝 DNS 名、LAN/远程地址、其他 IP 写法、凭据、查询参数、片段、编码路径和 HTTPS。此阶段不支持 API key 或认证服务。

一次 HTTP POST，使用 chat-completions 风格 JSON：`model`、两个 `messages`（system 指令和 user JSON）、`stream:false`、`temperature:0`、`max_tokens:4096`、`response_format:{"type":"json_object"}`。服务必须支持这些字段。没有自动探测或降级参数；兼容性须用实际服务另行验收。

user 内容包含任务、冻结选区有序字段及其类型约束、裁剪的 Inspector 诊断/引用/资产证据和输入指纹。没有读取源文件路径、brush 原文、注释、未选实体字段或 Broker capability。用户自己填入字段或任务中的内容仍会按预览发送，不能把它们当成自动脱敏的数据。

要求 HTTP 200、`application/json`、未压缩响应，`choices` 恰有一项，`finish_reason:"stop"`，`message.role:"assistant"`，content 为 JSON 字符串。拒绝工具调用、function_call、非空 refusal、截断输出、Markdown 围栏、流式输出以及损坏 JSON。返回内容格式如下，ID 和 expected 必须来自共享选区：

```json
{"reason":"说明（最多512字符）","ops":[
  {"op":"SetValue","entityId":0,"pairId":"2","expected":"10 20 30","value":"10 20 38"}
]}
```

这里的数字只作格式示意，不可用于任意 MAP。仅支持 1–64 项既有字段替换，不支持新建、删除、命令执行或远程工具循环。空操作被拒绝。主机补入当前授权会话的 baseRevision，复用 Broker 的选区、身份、前置值、版本、预算和语义检查。模型不能指定提交或绕过 FGD 校验。

提案 `evidenceKind` 为 `local_model_proposal`；可信传输层绑定 endpoint、model、requestHash，纳入 Diff 摘要，不能事后替换。模型返回的理由仍属于未验证内容。离线助手的 `offline_simulation` 标记保留。

## 生命周期和限制

`prepareLocalRequest` 只构建预览；`LocalRun::start` 需要可信 UI 的本次授权。发送前再检查草稿版本/凭据，收到响应后再次经 Broker 校验。取消、超时、HTTP/协议错误、超预算和旧版本均撤权，无应用层重试或其他服务回退。错误仅展示稳定错误码，不回显服务的原始错误文本。

Qt Network 为每次运行使用独立 manager，显式 NoProxy、禁用 Cookie/认证复用/缓存及 HTTP2，重定向不跟随。请求只使用字面回环地址，没有 DNS 解析入口。这些约束针对应用自身的连接，不是本地服务的 OS 沙箱或外发限制。

模型 ID 最多 128 字符且无空白/控制字符，任务最多 4096 UTF-16 字符。完整请求最多 384 KiB；响应 body 最多 64 KiB，读取缓冲最多 64 KiB+1 用于检测溢出。拒绝压缩；Content-Length 超限提前结束，无 Content-Length 的响应按读取量检查。默认等待最多 60 秒（包含整个传输），Broker 会话总寿命仍为 2 分钟。网络协议头与 Qt 内部缓冲不是这里声称的 body 配额。

## 验证

`tests/integration/local_provider.cpp` 用 `QTcpServer` 在 IPv4 回环随机端口提供确定性响应，检查实际 HTTP 内容、无授权不发送、精确预览、隐藏选区、来源指纹、代理旁路、拒绝重定向、取消/超时/析构、断线/认证/异常响应、旧版本及 UI 审阅/Undo。全部数据为合成输入，不依赖真实模型。IPv6 地址校验包含用例，IPv6 实际传输、模型遵循指令的质量及不同服务的参数兼容性尚未验证。

构建和回归使用 `msvc2022-p53`，输出 `build_qa/p53`。[验收报告](../../docs/P5.3-report.md)。实现所用重定向/缓存属性及响应中止和有界读取接口参考 [QNetworkRequest](https://doc.qt.io/qt-6/qnetworkrequest.html) 和 [QNetworkReply](https://doc.qt.io/qt-6/qnetworkreply.html)，编译以本机 Qt 6.8.1 头文件为准。
