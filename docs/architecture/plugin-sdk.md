# Plugin SDK 与宿主协议

P6 评审草案。插件可贡献菜单命令、资产检查器、只读诊断与事务提案。Qt 主机负责交互和权限，第三方 C++ DLL 及 Python 包各自在插件工作进程内加载。即使一个插件崩溃，编辑会话、预览和正在运行的编译任务仍由各自所有者管理。

## 清单与兼容判定

以下为合成插件清单示例。manifest 由主机读取并验证；在版本、入口和权限检查通过之前不执行插件。

```json
{
  "manifestVersion": 1,
  "id": "org.example.target-audit",
  "version": "0.2.0",
  "hostApi": {"major": 1, "minMinor": 0},
  "runtime": "python",
  "entry": "target_audit.py",
  "contributes": {"commands": ["scan"], "diagnostics": ["unused-name"]},
  "permissions": ["entities.read", "diagnostics.publish"]
}
```

原生插件使用 runtime=native，注明平台/架构、entry DLL 和 abiMajor。id 在安装范围唯一，命令及规则名以插件 ID 为命名空间；冲突、未知必需权限或不受支持的主版本在加载前报错。同一主版本中，主机 minor 须达到 minMinor，仅协商双方均支持的可选方法。入口必须解析在已核实的包根内；版本或包哈希变化重新核对授权，新增权限在获准前保持禁用。

## SDK 表面

| 层 | 契约 | 所有权与失败语义 |
| --- | --- | --- |
| 宿主 RPC v1 | hello / activate / invoke / cancel / deactivate；事件 document.changed、build.finished | 请求带 requestId、插件实例会话和 deadline；事件带序号及 revision/buildId，检测到缺口就重新查询快照 |
| C++ SDK | DLL 仅导出 C 调用约定的 gams_plugin_init_v1(hostTable, outPluginTable)；表含 structSize、abiMajor/minor、activate、invoke、cancel、shutdown | 仅传固定宽整数、长度标注 UTF-8 缓冲、opaque handle 和状态码。调用方提供缓冲或由原分配方释放，ABI 禁止 Qt/STL 对象与异常跨界 |
| Python SDK | activate(context)、invoke(command, args, context)、deactivate(context)；context 提供取消标志与代理方法 | 只向子进程的解释器加载脚本，返回 JSON 值；未捕获异常转为带 requestId 的插件错误 |
| 查询与提案 | context.entities、context.assets、context.diagnostics、context.propose 调用已授权工具 | 查询返回不可变 DTO。提案遵循 [Map Tools v1](ai-system.md)，同一 Diff、确认、版本校验与撤销栈 |
| UI 扩展 | 声明 action 标题、适用选区及可显示的诊断列 | Qt 渲染菜单与表格，插件进程不持有 QWidget、MAP 指针或编辑器句柄 |

主机调用 invoke 传 `{commandId, selectionIds, documentId, revision, args}`，插件以 `{requestId, result}` 或 `{requestId, error:{code,message}}` 回应。回调工具请求由 broker 依据已绑定实例授权；生命周期退出使挂起请求和句柄失效。命令必须能处理相同选区已被撤销、文档已关闭和主机取消。

## 权限与系统隔离

| 权限 | 允许的作用域 | 边界 |
| --- | --- | --- |
| entities.read / assets.read | 项目选定快照中的实体、只读资源描述或受限字节流 | 由 broker 按 ID 提供；禁止插件指定主机任意路径 |
| diagnostics.publish | 本插件命名空间的诊断与定位 | 主机标记来源；无权改写 Compiler Studio 既有报告 |
| map.propose | 为指定文档提交有界操作清单 | 无 commit、文件保存、发布和编译能力，确认只可来自可信桌面 |
| plugin.storage | 本插件的配额目录 | 主机按相对名代理；拒绝越界、链接替换和跨插件读取 |

**进程故障隔离与文件访问控制分别验收。** 仅拆进程仍可能以当前用户权限直接打开 MAP。Windows 首版拟用 AppContainer 或等效受限身份，工作区、原 MAP、构建历史和凭据对插件不可写；只授予运行包读取及私有临时区写入，项目数据通过 broker 传递。宿主同时限制网络、句柄继承和子进程，按作业设定资源预算。Python import 限制不承担系统权限隔离。若当前系统无法建立并验证所需边界，该第三方包保持禁用并显示原因。系统机制、解释器启动及 DLL 加载兼容性列为 P6 首个验证门槛。

## Windows 受限身份原型与启用门槛

P6 原型只加载随测试提供的合成 DLL 和脚本。桌面 broker 创建独立的受限身份、净化环境并显式传递所需 IPC 句柄；宿主验证身份、能力和进程约束后才装载样本。候选方案使用 AppContainer、显式文件 ACL 及受约束的 Job Object。下表描述待验证的边界；通过进程启动或崩溃恢复测试不足以放行。机制依据见 [AppContainer isolation](https://learn.microsoft.com/en-us/windows/win32/secauthz/appcontainer-isolation) 和 [Job Objects](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects)。

| 边界 | 合成对照与检查 | 必须留存的通过证据 |
| --- | --- | --- |
| 文件系统 | 宿主能读测试包、写自己的配额目录；尝试直接读取项目私有哨兵和写入合成 MAP、构建记录、其他插件目录，含链接别名 | 授权操作成功，越界操作被拒；哨兵文件及 MAP 前后指纹一致 |
| 网络 | 在测试机/隔离测试网设置可达的受控监听端，先用对照进程确认可达；再检查插件的外部和 loopback 连接 | 宿主无法连通，监听端无插件流量，获准的本地 broker IPC 仍可工作 |
| 子进程 | 宿主在执行插件代码前即纳入限制；令样本尝试启动无副作用的标记程序 | 创建请求被拒，进程观测中无标记程序；宿主终止后其任务全部结束 |
| 凭据 | 只在测试账户布置合成环境凭据、凭据存储哨兵与父进程私有句柄，确认对照进程能观察对应数据 | 两类插件均不能取得测试秘密或复用句柄；报表只记录哨兵编号和布尔结果 |

原生和 Python 宿主分别记录 Windows 版本、策略版本、宿主/运行时哈希、有效身份与各项结果。启用条件为四项均通过且本机启动检查匹配该验证组合。未测、跳过、失败、证据过期或环境变化时保持第三方插件禁用，界面显示缺失项。重测成功后仍须用户为具体插件授权。当前阶段只评审方案，尚无隔离实测结果。

## 启用、禁用与崩溃

用户在插件页查看版本、权限、启用范围和最近错误。启用时先做清单协商再拉起单插件宿主；初始化成功才注册贡献点。禁用先注销入口、撤销凭据和在途提案，再请求停止；超时结束该工作进程。已确认事务仍可由作者撤销。崩溃显示插件 ID、命令与诊断，清理未完成请求，主程序继续运行；频繁崩溃停止自动拉起，支持用户手动重启。插件私有数据按版本迁移并保留旧版本恢复路径。

P6 用同一组合成插件（C++/Python 各一份）验证发现、加载、读实体、提案经确认、禁用。验收还须覆盖错误 ABI、未知权限、过期令牌、超时、崩溃、迟到响应，以及在受限身份下写源文件被系统拒绝。以上均为规划用例。
