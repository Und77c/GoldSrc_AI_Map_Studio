# Beta版 22 发布验证

2026-12-18，Windows x64，MSVC 2022、CMake Ninja Release、Qt 6，x86 通过 WoW64 运行。使用合成固体、仓库房间和 RMF 样例。未打开真实地图，未启动游戏或 HLDS，未在原生 32 位 Windows 验证。未测游戏帧率。

## 结果

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 80,866,217 | `b01459f9871a03ebe435747e59b214299edbcbbeb9a992814f6f1155ad6ebca7` |
| Windows x86 | 100,747,174 | `0cf2477b6cfc4562d03eb1e1a21bd233325fecab4de2a639bc3ba42c975efc34` |

- 核心与编译测试 x64 通过 315 项。缺少 VHLT，跳过 3 项，另有原已禁用的 2 项。
- 更新测试 x64 与 x86 各通过 15 项，包括实际 ZIP 和签名、架构选择、篡改拒绝、失败回滚。两个包均未携带 Qt OpenGL 模块、软件 OpenGL 或 ANGLE。用只含模拟 `Qt6OpenGL.dll` 条目的 ZIP 验证签名脚本会拒绝该包。
- Beta 21 的两个 ZIP 先与 GitHub 的 SHA-256 比对。沿用其中的编译器，每个文件均按字节比对。两种便携包均在隔离 PATH 下验证启动、RMF 导入与 MCP 初始化。x64 另测本地 HTTP、共享运行库和导入结果一致性。
- 分别从 Beta 21 原版 ZIP 解压，添加合成地图，调用 `v0.1.0-beta.21` 的安装脚本升级。升级前后均通过启动测试。x64 的 470 个文件与 x86 的 645 个文件逐个匹配新 ZIP，新增地图内容不变。旧目录中未被新包覆盖的文件会保留，包括历史 DLL。

## 桌面回归

两种架构各选取 326 项，另有 1 项原已禁用。两边均通过 25 项固体转 MDL 测试，覆盖立即转换、F9、局部切分、露出区域、贴图坐标和回读。主程序标题与内置版本号验证通过。即使旧设置选择 OpenGL，主视口和 F5 日志均为 Vulkan，显卡为 NVIDIA GeForce RTX 5070。

x64 首轮 326 项通过。x86 首轮 320 项通过，跳过 2 项需要硬件光追的测试和 1 项限定 64 位的密集场景测试。另有 3 项首次未通过。

- 网格缩放等待图层释放、F5 帧率归零均在独立进程和随后合并复测中通过，未修改断言，首次超时原因未确定。
- 光追禁用项悬停提示在不同入口出现间歇性超时。Qt 的 QWidget 鼠标移动在无按键时会依赖系统光标。改用 QWindow 注入鼠标移动后，合并复测均通过，但 x64 连续三轮有一轮仍未收到提示。最终在移动到实际项目后发送 Qt 的 QHelpEvent，直接验证控件产生的浮窗、文字、移开消失及切换语言。未修改应用。这项测试不衡量系统发出提示事件的延迟。排查过程保留在 `retry-x86-*.log`、`hover-repeat.log` 和 `final-x86.log`。

最终重新构建两种架构的界面测试，执行 `controls.ps1 -Name tooltip`。两边各 3 项合并复测通过，悬停用例各额外重复 3 次均通过。按用例去重后 x64 通过 326 项，x86 含复测通过 323 项。改动仅涉及测试代码，两种架构的应用程序均与签名包一致。记录见 `tooltip-*.log`、`tooltip-*.xml`，中间尝试见 `window-*.log`。

## 复测方法

1. 在 VS 2022 对应架构的开发环境中，用 CMake Release 和 `BUILD_TESTING=ON` 配置独立的 `build_release/publish-beta22/x64` 和 `x86`，运行 `cmake --build <构建目录> --target gams gams_ui_tests gams_update_tests`，x64 另构建并运行 `gams_tests.exe`。
2. 使用 Windows 原生 Qt 平台和干净的便携包副本。运行 `gams_ui_tests.exe --gtest_filter=BrushMdl.*:MapEditor.F9IgnoresLegacyConverterSettings:EditorLayoutTest.BetaTitle*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.Vulkan*:EditorLayoutTest.*RayPreview*:BrushSelection.*` 可复测主要改动。切分和贴图精度判定见[斜面及不规则面测试](mdl-cut.md)。本轮固体测试使用本地已有的 SDHLT、`GAMS_MDL_COUNT=128` 和 16,384 个固体的合成选区。
3. 按[更新说明](../../services/updates/README.md)签名，设置 `GAMS_TEST_RELEASE_MANIFEST` 为本次 `latest.json` 绝对路径，分别运行 `gams_update_tests.exe`。用旧版安装器验证升级和地图保留。
4. 本地 `build_release/publish-beta22/` 保留完整筛选条件 `checked_tests.py`、`core.xml`、双架构 `checked-ui-*.xml`、`checked-update-*.xml`、`upgrade-*.log`、`pack-*.log`、`rejection.log`、`verify-local.log` 和构建记录。
