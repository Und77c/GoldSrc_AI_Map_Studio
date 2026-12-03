# 模块依赖、目录与兼容性审计

状态为待评审设计。路径以仓库根目录为基准。下表左列是本轮读到的实际入口，右列是拟增加的接口。

| 实际模块及入口 | 已有职责与限制 | 接入决定 |
| --- | --- | --- |
| `core/project/project.cpp`，Project::open/create、newWorkspace | v1 project.gams 定位 MAP/WAD/RAD/BSP；独占建工程、检测游戏树、为每次编译分配 UUID | 保留读取和创建语义。新增编辑会话资料存项目私有目录，打开旧工程不触发迁移 |
| `core/map_core/source.cpp`，mapInfo、worldWads、hashFile | 读取指纹、编码线索和首实体 wad 值的字节范围；跳过 brush 内部。mapInfo 对无法解析的 wad 可返回空，构建暂存时另行严格检查 | 保留旧函数与 128 MiB 检查边界。P2 增设 document/transaction；编辑必须得到明确的解析状态 |
| `core/bsp_core/bsp.cpp`，readBsp、inspectBsp | 验证 v30 的 15 个 lump、实体引用及光照跨度，Bsp 返回计数、纹理表和未解析目标；局部遍历数据生命周期止于解析 | P1.6 增加只读实体投影，P3 增加可选场景/碰撞提取，共用经边界校验的读取逻辑；保留轻量检查接口 |
| `services/qa/qa.cpp`，evaluate、Report | 写 schema v1 的 JSON/HTML；ERROR/FATAL 影响失败判定，HTML 转义，旧 location 为文本 | 可选的证据索引由新服务维护，关联 v1 finding；历史报告可独立回读 |
| `services/compiler/adapter.cpp`、`build.cpp` | 按阶段探测和验证 argv；stageInputs 对副本重写 WAD 路径，复核哈希；seed 核对输入清单、工具族和前序产物 | 保留 BuildRequest/build 入口；新增上层快照编排，不向适配器注入 UI、AI、Godot 或插件 |
| `apps/desktop/window.cpp`，Window | 使用 QtConcurrent、QFutureWatcher、QProcess 所在任务线程及取消标志；窗口持有项目、标签页与作业状态 | 逐个增加页面和控制器；文档版本独立于当前编译作业。切换选中实体不取消后台构建 |
| `services/ipc/README.md` | 仅预留已校验 BSP 路径、SHA256、request_id 和版本，无运行时传输实现 | P3 延续字段与独立进程边界，细化握手、快照与重连 |

### 当前构建依赖

实际 CMake 目标为 `gams → gams_ui → gams_compiler → {gams_project, gams_map, gams_qa}`，以及 `gams_qa → gams_bsp`。三个基础目标依赖 gams_settings 与 Qt6::Core，UI 另接 Widgets、Concurrent。BSP 和 MAP 的公开头当前共用 core/project/result.h。现有可执行入口与测试目标可单独构建，不引入 AI、Godot 或插件宿主作为必装项。

### 拟议依赖（调用方 → 被调用方）

| 调用方 | 允许依赖 | 交付的数据 / 防止循环的约定 |
| --- | --- | --- |
| Entity Studio、Brush Editor、Qt 会话控制器 | Map Tools、MAP Core 的不可变查询视图 | 同一事务队列，选区持有 ID。撤销栈归文档；控件释放不影响历史 |
| MAP Core | Entity 值类型、Geometry 值类型、基础 Result | 独占语法树、持久化和事务。Entity/Geometry 通过 ID 关联，禁止反向持有文档 |
| Entity QA、Inspector 聚合层 | 只读 Entity/BSP 视图、规则档案、资产查询 | 上游产生带定位的诊断；聚合层按版本组合证据，向界面发布，不回调写图 |
| Asset Manager、Model Browser | 资产读取器、工程搜索根；浏览器另调 Map Tools | 管理器返回 AssetId、指纹与解码摘要；拖放由 UI 转成实体提案 |
| 编译编排 | 快照导出、资源预检、现有 compiler/qa | 固定输入后才调用 build；结果按 build_id 发布。模型服务不参与四阶段执行 |
| Preview Bridge | 只读 MAP/BSP 场景导出、IPC | Qt 经本地通道传场景句柄；Godot 持有派生渲染资源。事件仅更新选区或预览状态 |
| Python AI Gateway、C++/Python 插件宿主 | 各自版本化 RPC、受控 Map Tools | 只能得到限定视图和提案句柄；凭证、权限与最终提交留在主机侧 |

### 目标目录

现有目录在原位置演进。表中“拟增”的子目录随对应阶段首次交付，本轮仅创建文档。

| 路径 | 内容与所有权 | 时机 |
| --- | --- | --- |
| apps/desktop/；拟增 panels/、session/ | Qt 外壳、实体/资产/QA 页、会话与确认界面 | P2 起 |
| core/project/、core/map_core/、core/bsp_core/ | 保留当前目标；在 map_core 下增 document/、transaction/，在 bsp_core 下增只读视图 | P1.6–P3 |
| core/entity/、core/geometry/、core/assets/ | 拟增实体视图及引用规则、平面/凸体/坐标、MDL/SPR/WAD3 数据类型与解码器 | P1.6–P4 |
| services/qa/、services/compiler/、services/ipc/ | 现有 QA 与编译；IPC 从预留说明扩展为独立传输组件 | P1.6–P5 |
| services/map_tools/、services/asset_manager/、services/inspector/ | 拟增事务入口、资源搜索与索引、证据聚合 | P2/P4/P5 |
| preview/godot/、services/preview_bridge/ | 独立 Godot 工程；Qt 侧进程生命周期及快照导出 | P3 |
| python/ai_gateway/、apps/plugin_host/、python/plugin_host/、sdk/ | 提供者适配、受限本机宿主、脚本宿主、C ABI 与 Python 客户端 | P5/P6 |
| resources/、docs/、tests/ | 保留 v1 schema 与 P1 证据；新增 resources/protocols/ 和各模块合成夹具、契约及集成测试 | 按阶段 |
| 项目运行目录 .gams/ 与 build_qa/、build_release/ | 前者拟存草稿、只读快照及缓存；后两者沿用每构建独立工作区。派生物不回写源资产 | P2 起 |

### 从编辑版本送入 Compiler Studio

P2 拟让“编译当前草稿”和现有路径型工程都经过同一快照入口。路径型工程先登记磁盘导入 revision。编排层将 MAP 与有序 WAD、显式 RAD 等编译输入冻结并校验，以临时 Project 指向快照中的输入，保留 project.root。随后调用现有 build 分配独立工作区，只在该轮 level.map 改写 WAD。失败任务保留日志与状态，版本与构建通过附加记录连接。快照身份、种子复用和历史差异见[版本管理](version-management.md)。

P4 在同一快照上查 MDL/SPR 与纹理，分别列出已找到、同名冲突、缺失和运行时未知项，记录搜索顺序、唯一资源数、引用次数、字节数与指纹。缺少编译输入沿用已有构建失败语义；运行时外观依赖按资源配置报告。P5 在新索引中用 build_id、对象位置和规则连接预检、BSP QA 与 AI 建议。BSP 序号与 MAP 实体的映射只有在有证据时才允许从历史诊断跳回源选区。

### 实施约束

Asset Manager 按来源位置提供双向查询，供预检、模型浏览和历史比较使用。各格式的边、同名候选的选择与引用计数见[资源依赖图](asset-dependency.md)。

旧 schema、CompilerAdapter 枚举与单阶段种子沿用既有语义，包括 HLTools 旧标签。新字段使用可选附属记录，未来破坏性格式变更提供新版本读写器。新增模块配 GoogleTest 或对应进程的契约测试、README 入口和开发记录。当前 CMake presets 的 binaryDir 指向 out/；后续实施应显式选择项目下独立 build_qa 或 build_release 软件构建目录，与地图任务的 UUID 目录分开。本轮未改 preset。
