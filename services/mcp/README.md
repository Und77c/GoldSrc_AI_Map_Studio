# GAMS 地图助手

在 GAMS 打开 **扩展 → MCP 服务**。**扩展 → AI 地图助手** 面板顶部也有同一入口。

- **Streamable HTTP**。点击 **启动服务 → 复制地址**，在同一台电脑的 MCP 客户端中新增 HTTP 服务并粘贴地址。默认地址为 `http://127.0.0.1:38765/mcp`。端口已占用时可更换后重试。关闭设置窗口后服务继续运行，点击停止或退出编辑器即结束监听。运行 HTTP 服务需要 ASP.NET Core 8 运行时。
- **stdio**。点击 **复制 stdio 客户端配置**。支持 `mcpServers` 的客户端可以合并这段 JSON；分栏设置的客户端使用其中的 `command` 作为程序路径，参数留空。由客户端启动服务，可以独立于编辑器运行。

连接后可告诉 AI「检查这份 RMF 的资源，测一下预览卡顿」，附上本机地图的绝对路径。如有独立资源包，也可以附上资源目录。工具读取磁盘上的版本。要检查正在编辑的草稿，可以先另存为副本。此服务监听本机回环地址，客户端连接需要在这台电脑上发起。

| 工具 | 输入 | 输出 |
| --- | --- | --- |
| inspect_map | 地图路径，可选资源目录 | 源地图实体与固体数、载入的 WAD、纹理警告、实体引用的模型或音效问题及位置 |
| benchmark_preview | 同上 | 固定相机，按四个方向分别测 800×450 和 480×270 的单帧渲染耗时 |
| read_tutorials | 制图问题 | 匹配的文章、URL、段落、哈希和本机正文校验状态 |

资源按指定资源包、原图所在目录的顺序查找，识别包内同名的资源子目录。WAD 优先匹配 worldspawn 声明的文件名，再加载这些目录下的其他 WAD。实体缺失信息以结果中的搜索目录为准。WAD 中可读的纹理可以直接使用。分析只读取原文件，RMF 导入产生的中间 MAP 存放在临时目录。

服务返回本机测量数据，建议由相连的 AI 客户端生成。GAMS 无需单独的模型账号或密钥。检查结果返回发起调用的客户端。

## 可选的 Codex 插件安装

在项目根目录运行以下命令。使用项目既有的 MSVC 2022、Release Qt 6、.NET 8、GoogleTest 和已配置的 build_qa/editor。打包脚本使用项目 .deps 中的 Qt。安装后打开 Codex 新对话即可使用。

~~~powershell
cmake -S . -B build_qa/editor
cmake --build build_qa/editor --config Release --target gams_mcp_tests
$env:PATH = (Resolve-Path '.deps/bin').Path + ';' + $env:PATH
$env:QT_PLUGIN_PATH = (Resolve-Path '.deps/plugins').Path
ctest --test-dir build_qa/editor -C Release -R '^mcp_stdio$' --output-on-failure
.\services\mcp\package.ps1
codex plugin marketplace add (Resolve-Path build_qa/gams-marketplace).Path
codex plugin add gams-map-studio@gams-local
~~~

市场位于 build_qa/gams-marketplace。安装的插件自带服务程序、Qt 库和地图导入器，运行 RMF 导入器需要本机 .NET 8。卸载插件可运行以下命令。

~~~powershell
codex plugin remove gams-map-studio@gams-local
~~~

## 测量口径

地图导入时间只覆盖导入器和文档解析。渲染测试在软件预览器中进行，固定模型距离 500。相机取第一个玩家出生点上方 17 单位，找不到出生点时采用编辑器默认相机。每个方向和分辨率先预热一帧，再采五帧，两种分辨率交替测量，报告中位数和最慢一帧。结果排除了窗口刷新、输入和游戏引擎，适用于同机同视角比较。
