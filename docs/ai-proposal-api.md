# AI 建议窗口的 HTTPS 接口

历史版本记录。当前版本通过[扩展菜单中的 MCP 服务](../services/mcp/README.md)连接外部客户端。

## 使用

1. 在实体工作台选择一个实体，打开「AI 建议…」。要试高度调整，可用项目自带的合成地图 `tests/fixtures/ai/proposal.map`，选择含 `origin` 的实体。
2. 在顶部选择「AI 接口（OpenAI 兼容 HTTPS）」。在「配置列表」中选择「新建配置…」，输入名称，例如「工作账号」。填写完整接口地址，例如 `https://api.openai.com/v1/chat/completions`，再填该服务的模型 ID 和 API Key。
3. 点「测试连接」。测试用所填 Key 向指定模型发送一条固定消息，最多等待 30 秒。成功后可点「保存配置」。用同一 Windows 用户再次打开「AI 建议」时，程序会自动选中 HTTPS 接口并填好地址、模型和 Key。更换这三项中的任何一项，都需要重新测试才能覆盖旧配置。测试可能消耗少量 API 额度。
4. 输入任务，例如「把 origin 的第三个数增加 8，保留前两个数」。在「请求预览」核对任务、选中字段和本地检查结果。字段值可能含有本机路径，例如 `worldspawn` 的 `wad` 字段。勾选同意后点击「发送请求并生成建议」。
5. 在「建议改动」核对原值和建议值，有警告时查看「建议检查」并确认。应用后可以撤销。关闭窗口会丢弃待审阅的改动。

## 切换或清除已保存的接口

从配置列表选中名称即可切换，下次打开会恢复上次选中的服务商。旧版接口显示为「默认配置」。要改名或更新参数，选中已有记录，修改后测试并保存。要另外建一套，请先选「新建配置…」。配置名称最多 64 个字符，重名时会提示修改。

在「保存配置」旁点击「清除配置」，核对名称后点「确认清除」。当前窗口会清空三个接口字段，其余配置仍可从列表选择。删完最后一套后，下次打开会回到离线模式。

## 接口要求

服务需支持带 Bearer 认证的 HTTPS POST，地址以 `/chat/completions` 结尾，可以包含服务商的路径前缀。URL 中不能带凭据、查询参数或片段。使用 Qt 默认 TLS 证书验证，直连所填服务，拒绝重定向。API Key 通过 Authorization 请求头发送，窗口以密码形式显示，工程文件、JSON 请求预览和提案来源记录均不保存该密钥。修改接口地址会清空当前输入的 Key。重新进入 HTTPS 模式时，已保存的地址、模型和 Key 会一起恢复。

请求使用 system 和 user 消息、非流式输出、JSON 对象模式、`temperature: 0` 和 `max_tokens: 4096`。服务与模型需同时接受这些参数，并按提示返回包含 `reason` 和 `ops` 的 JSON。每项操作只能替换选中实体的一个已有字段。程序会重新检查字段身份、原值和草稿版本。传输最多等待 60 秒，响应正文上限为 64 KiB。[提案 JSON 契约](../services/ai/local_provider.md) · [Chat Completions 接口参考](https://platform.openai.com/docs/api-reference/chat/create)

## 开发记录

新配置以独立 ID 存入 `ai/httpsProfilesV2`，每条记录含显示名称和 DPAPI 加密的接口信息。旧的 `ai/httpsProfileV1` 记录可以直接读取并命名。保存名称和选中 ID 供列表使用，枚举名称无需解密 Key。清除按选中 ID 进行，也能移除无法解密的记录。

「保存配置」只在当前三项设置通过连接测试后启用。写入前，程序将这三项一起序列化，并以 Windows 当前用户身份调用 DPAPI 加密，将密文写入用户应用设置的一项记录。恢复时先解密并检查字段，整个过程不发出网络请求。无法恢复时可重新填写、测试并保存。[Windows 数据保护接口](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata)

连接测试共用 HTTPS 传输、Bearer 认证、证书校验和 Chat Completions 回复解析。测试固定发送 `{"ping":true}` 和一条系统指令，输出上限为 64 tokens。收到含布尔值 `"ok":true` 的 JSON 回复后才显示成功。测试不读取地图上下文，修改接口配置会清除旧结果，关闭窗口会中止等待。

扩展已有 P5 模型传输和提案窗口。本机 HTTP 与带密钥的 HTTPS 分别校验，HTTPS 模式只接受字段修改提案。切换接口、修改地址、模型、任务或密钥都会重置共享确认。经主机验证的结果记录为 `https_api_proposal`，含服务地址、模型 ID 和请求指纹。

## 验证记录（2026-11-28）

**配置列表实测**　新版在 `build_qa/editor` 完成 MSVC 2022 Release 构建，并通过桌面启动检查。71 项相关回归测试通过，其中 11 项 HTTPS 测试在 Windows 原生界面复测通过。使用两个本机模拟服务验证了独立的地址、模型和认证头，以及切换时撤销共享确认、重开恢复上次选择、旧记录改名、重名保护和单项删除。测试使用合成 Key，未调用真实服务商。日志位于 `build_release/ai-profiles-regression.log` 和 `build_release/ai-profiles-native.log`。

**清除配置实测**　MSVC 2022 Release 构建通过。69 项相关回归测试全部通过，其中 9 项 HTTPS 测试在 Windows 原生界面复测通过。使用临时设置和合成 Key 验证了取消保留、确认删除、再次打开后字段为空，以及清除损坏记录时保留其他设置。日志位于 `build_release/ai-clear-profile-regression.log` 和 `build_release/ai-clear-profile-native.log`。

**保存配置实测**　MSVC 2022 Release 构建通过。67 项桌面及传输测试全部通过，其中 7 项 HTTPS 测试又在 Windows 原生界面复测通过。测试使用临时用户设置、本机模拟服务和合成 Key，覆盖测试成功后手动保存、失败后保留原配置、重新打开回填三项且不联网、4096 字符 Key 加密落盘及损坏记录拒绝加载。日志位于 `build_release/ai-save-profile-regression.log` 和 `build_release/ai-save-profile-native.log`。

**测试连接实测**　新增按钮后，65 项桌面及传输回归全部通过，其中 5 项 HTTPS 测试在 Windows 原生 Qt 平台复测通过。本机模拟服务验证了空任务可测试、鉴权失败可重试、响应内容不符合要求时提示失败、超时、切换模型时取消旧请求，以及测试后依旧能单独生成提案。日志位于 `build_release/ai-connection-regression.log` 和 `build_release/ai-connection-native.log`。

**实测**　MSVC 2022 Release 构建已生成 `build_release/Release/gams.exe`。使用合成数据运行了 64 项核心测试、63 项桌面及传输测试，全部通过，另通过离线助手审计。新增的 3 项 HTTPS 测试也在 Windows 原生 Qt 平台复测通过。

本机 TLS 模拟服务收到了与预览一致的请求正文和测试用 Bearer 头。测试覆盖未授权、证书不受信任、重定向、无访问权限、限流，以及成功建议经确认应用和撤销。测试根证书仅在单项测试进程内临时信任。记录位于 `build_release/ai-api-core.log`、`build_release/ai-api-ui.log` 和 `build_release/ai-api-native.log`。

**未验证**　真实服务商账号、具体模型的参数兼容性、生成质量和公网延迟均未做实测。
