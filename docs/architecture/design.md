# GAMS-P1 技术设计
Qt Widgets 主窗口负责项目操作与展示。project.gams 是可移植的 JSON 描述。历史直接读取各独立 build_id 的 manifest.json，无需数据库。
桌面层依赖 Compiler Studio、QA 和项目模型。编译服务依赖项目模型、MAP 指纹与 QA。QA 消费 BSP 检查结果。BSP 核心不依赖界面或编译服务。
先启动桌面外壳，再验证只读 BSP 检查、报告、项目持久化、隔离构建、后台进程和 UI 集成。每步使用独立合成输入。
运行边界为用户显式配置的本机可信编译器。工作目录隔离防止普通编译器的同名输出覆盖输入，不构成对任意程序的操作系统沙箱。

## 模块边界

| CMake 目标或目录 | 对外接口 | 职责 |
| --- | --- | --- |
| gams_project | Project::create、Project::open、newWorkspace | 新项目独占发布、路径解析、游戏目录与链接保护、原子分配 build_id |
| gams_map | mapInfo、hashFile、worldWads | 指纹、编码判定、解析首个 worldspawn 的 wad 键并保留字节范围 |
| gams_bsp | inspectBsp、readBsp、Result<Bsp> | 验证成功后返回结构统计，错误包含规则、说明和位置 |
| gams_qa | evaluate、Report::json / html / save | 保存一致的结构化诊断和 HTML 转义报告 |
| gams_compiler | CompilerAdapter、BuildRequest、build | 只接受阶段枚举和类型化参数，验证能力、复制输入、执行任务、复核哈希 |
| gams_ui | Window | Widgets 项目操作、编译、检查、历史、配置、日志与错误定位 |
| services/ipc | 预览接口契约 | 描述未来的进程边界 |

## 任务生命周期

窗口为每个编译任务创建独立适配器。QtConcurrent 承载后台任务，QFutureWatcher 把最终结果送回 UI 线程。QProcess 在工作线程中读取两个通道并检查原子取消标志和单调时钟。GUI 定时成批读取日志行。运行时关闭主窗口会先请求取消，待任务结束后关闭。

构建清单从 preparing 到 running，再到 succeeded、failed、cancelled 或 timed_out。编译器错误行即使伴随退出码 0，也会使阶段失败。每个阶段完成后保存清单。报告和清单采用同目录临时文件提交。进程或主机被强制终止时，磁盘可能保留 preparing 或 running 的清单，历史按其实际保存值显示。

BSP 检查独立于编译，能直接打开已有 BSP。单独检查的结果可以显式保存到新 QA 目录。编译任务资料使用文件系统和 JSON，项目格式见 resources/project.schema.json。
