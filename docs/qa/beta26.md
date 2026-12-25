# Beta 26 发布验证

2026-12-25，版本 `0.1.0-beta.26`，更新序号 28。起点为 `7db42e6` 加上本地 437 个文件的变更。Windows x64、MSVC 2022、C++20、Qt 6 Widgets、CMake Ninja Release、GoogleTest。使用合成数据和仓库固定样例。

## 剪贴板修复实测

首次运行界面测试时找不到 Qt6Test.dll。将对应架构的 Qt bin 加入测试进程的 PATH 后，79 项 Windows 界面测试中有 1 项失败。框选一个固体和两个点实体后立即复制粘贴，草稿修订号仍为 5，预期为 6。其余 78 项通过。另有 10 项核心、32 项图形、G 抓取压力、F5 漫游压力和启动脚本测试通过。

| Windows 原生剪贴板操作 | 修复前 | 修复后 |
| --- | --- | --- |
| 先写入不支持的格式，再复制混合选区并立即粘贴 | 3 次均未启用粘贴与特殊粘贴 | 3 次通过，撤销后字节与原稿相同 |
| 延迟剪切，处理界面消息后粘贴 | 2 次都变成复制，出现 2 个固体和 6 个点 | 3 次通过，保留 1 个固体和 4 个点，外部替换剪贴板会取消预览 |
| 原用例 CopyOneBrushAndPoints | 首次失败 | 连续 3 次通过 |

`MapEditor::publishSelection` 立即刷新粘贴动作，并通过弱指针识别自己的写入通知。专项构建启用 `GAMS_VULKAN_FAULT_TESTS`，过期帧恢复和低显存纹理回收 2 项通过，模拟编译器校验 4 项通过。正常发布构建关闭故障注入。

```powershell
python -B tests/integration/launcher.py
& "$b/gams_ui_tests.exe" '--gtest_filter=MarqueeActions.ImmediatePaste*:MarqueeActions.ClipboardNotifications*:MarqueeActions.CopyOneBrushAndPoints' --gtest_repeat=3
```

本地专项记录保存在 `build_qa/github-1225`，包括 `ui/results.xml`、`red.log`、`cut-red.log`、`green.log`、`fault/results.xml`、`probe/results.xml` 以及构建日志与压力测试数据。

## 发布回归中的修正

- x64 首轮桌面回归 62 项中 2 项失败。英语、俄语、日语、韩语均缺少「实体报告…」「正在接续 G 移动，可滚轮调距离、左键放下或 Esc 取消。」「选区已变化。」三条翻译。补齐资源并重新链接两种架构，x64 两项复测通过。原始结果为 `first-regression-x64.xml`。
- x86 首轮图形组 2 项失败。核实 `hardware::cacheCap` 的 32 位上限为 256 MiB，`WalkGpu::prepareLitBrushes` 在 32 位下逐帧提交光照几何。原测试对两种架构都要求至少 512 MiB 和光照几何常驻。修正测试，保留 x64 断言。两种架构都继续检查画面、贴图复用和切换后释放。
- `first-samples-gpu-x86/vulkan_budget.csv` 的 24 轮切换每轮 12 帧。12 轮普通场景的 132 个后续帧均未重复上传几何。12 轮光照场景的 144 帧每帧上传 360 字节几何，静态缓冲为 0。x64 光照组后续帧未重复上传几何。以上是合成场景的实际数据，没有推算真实地图性能。

## 最终回归结果

按架构与用例名去重，x64 通过 402 项，x86 通过 396 项、跳过 2 项。下表为各组的通过次数，同一项可以出现在不同组。两次首次失败的结果均单独保留。

| 合成测试组 | x64 | x86 |
| --- | ---: | ---: |
| 地图、资源、教程、FGD 与编译配置 | 122 | 122 |
| 新功能界面及剪贴板修复 | 81 | 81 |
| Vulkan、硬件配置与缓存 | 32 | 27 |
| G 键连续移动和 F5 漫游压力 | 2 | 2 |
| 多语言、手册、教学和更新入口 | 62 | 62 |
| Windows 原生窗口、BSP、最近地图、特殊粘贴等 | 94 | 93 |
| 关联图与离屏复制测试 | 3 + 8 + 15 | 3 + 8 + 15 |

旧 OpenGL 设置下 MAP、F5 均报告 Vulkan，另有 BSP 视口连线和遮挡检查。显卡为 NVIDIA GeForce RTX 5070。x86 没有可用的 Vulkan 光线查询设备，跳过 `RepeatedShadowBatchesAndAtlasTiming` 和 `ResidentLightingRayShadowMatchesStreamedOccluder`。x64 两项通过。百万固体吞吐、超过 256 MiB 的常驻世界几何和两项大显存模型测试仅在 x64 运行。构建有变量遮蔽、类型转换和 Qt 弃用等警告。

## 发布附件

| 文件 | 字节 | SHA-256 |
| --- | ---: | --- |
| GAMS-0.1.0-beta.26-win-x64.zip | 82,376,937 | `e473a3a9885e08b2d0bdf4bd761696539b7e4bee4fca67bb4e1c3283af6b7c0b` |
| GAMS-0.1.0-beta.26-win-x86.zip | 102,118,947 | `1f88b1e12ffec3201e289706c9c717118066dc6c2b59ad1760afe1a77f22723d` |
| latest.json | 1,721 | `0d91c98951ffe45700d9bf935e039a483074129a5a3251f9053112dc17d4bae5` |

从与 GitHub 摘要一致的 Beta 25 便携包沿用依赖和工具，更新桌面与 MCP 程序、手册、使用说明和更新记录。两种包均使用独立目录，验证启动、RMF 导入和 MCP 初始化。x64 另验证 JMF、VMF、RMF 导入一致性和本地 HTTP 服务。编译器更新条目与上版一致，按官方发布信息核对了 URL、长度和摘要。未从上游下载编译器。

两种架构各自在解压副本上通过 18 项签名、更新与安装回滚测试、62 项桌面测试和 4 项最近地图测试。x64 共 470 个文件，x86 共 645 个文件。包内未发现 OpenGL 或 ANGLE 模块。用 Beta 25 标签中的原安装脚本升级隔离副本，升级前后均能启动，逐一比对新包文件一致，额外合成 MAP 字节不变。详见本机 `audit-packages.log`、`upgrade-x64.log` 与 `upgrade-x86.log`。

## 复现与范围

分别在 MSVC 2022 x64 和 x86 开发环境中用对应架构的 Qt 配置 CMake，设置 GoogleTest、Vulkan 头文件和 qsb 路径。工作目录为 `build_release/publish-beta26`，保留各组同名过滤清单、日志、XML 和 CSV。以下命令展示代表性用例。两个发布构建均关闭独立视口、详细跟踪、在线助手和故障注入。

```powershell
$r = 'build_release/publish-beta26'
$b = "$r/x64"  # x86 使用对应的子目录和 Qt
cmake --build $b --target gams gams_tests gams_ui_tests gams_update_tests -j 5
$env:QT_QPA_PLATFORM = 'windows'
& "$b/gams_tests.exe" '--gtest_filter=MapDocument.*:BspInput.*:SkyBox.*:Adapter.*'
& "$b/gams_ui_tests.exe" '--gtest_filter=MarqueeActions.*:DoorPreview.*:Grab3D.Regrab*:EditorLayoutTest.Language*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
$env:GAMS_TEST_RELEASE_MANIFEST = (Resolve-Path "$r/latest.json").Path
& "$b/gams_update_tests.exe"
```

完整发布流程见[更新说明](../../services/updates/README.md)。x86 在 WoW64 下测试。未验证原生 32 位 Windows、其他显卡、真实地图、游戏或 HLDS。未运行全部仓库测试，未估算性能收益。
