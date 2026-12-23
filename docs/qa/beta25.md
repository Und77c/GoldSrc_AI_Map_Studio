# Beta版 25 发布验证

2026-12-23 · 版本 `0.1.0-beta.25`，更新序号 27。源码基线为 `b8d24ce`。Windows x64 主机，MSVC 2022、C++20、Qt 6 Widgets、Ninja Release、GoogleTest。x86 在 WoW64 下运行，关闭详细记录、实验视口和在线助手。仅使用合成数据、仓库固定样例和隔离的旧版副本。

## 实测

| 项目 | Windows x64 | Windows x86 |
| --- | ---: | ---: |
| 核心、FGD、MAP、BSP 和教程 | 86 通过 | 86 通过 |
| 桌面、旧 OpenGL 设置下的 Vulkan、手册和更新界面 | 62 通过 | 62 通过 |
| 新功能与特殊粘贴回归 | 105 通过 | 104 通过，1 跳过 |
| 解压副本复跑桌面和最近地图测试 | 62 + 4 通过 | 62 + 4 通过 |
| 解压副本的签名、更新和安装回滚 | 18 通过 | 18 通过 |
| ZIP 文件总数 | 470 | 645 |
| 与 Fix 2 逐字节相同的编译工具文件 | 27 | 18 |

新功能组覆盖实体关联图、实体仓库、BSP 属性与整链复制、最近地图、特殊粘贴、F5、视口恢复、光照和大选区线框。Windows 原生界面检查 Vulkan，系统剪贴板操作使用 Qt 离屏平台隔离。解压后的便携程序能独立启动，RMF 导入和 MCP 初始化成功。x64 另对比两版 JMF、VMF、RMF 的导入结果并检查本机 MCP HTTP 服务。

两包都不含 Qt OpenGL、软件 OpenGL 或 ANGLE 模块。用 Beta 24 Fix 2 对应架构的原安装脚本升级临时副本。升级前后均能启动，目标文件逐一匹配新 ZIP，额外的合成 MAP 内容未改变。签名清单的版本、序号、架构、大小和摘要与实际 ZIP 一致。

| 附件 | 字节 | SHA-256 |
| --- | ---: | --- |
| x64 ZIP | 82,180,768 | `5cb78875e7f06c2d562663f2848832202f0338e3129889bc57f50185e8efd543` |
| x86 ZIP | 101,956,412 | `f03cc6f7de5aa1be5fbb86c4d720572098bd98247fe7401e98a36cb5c15b03cc` |
| latest.json | 1,721 | `2f39855807805043fca1a4d978f6997d79fe18d7a95b23c454052b3de529c22c` |

## 首轮问题和复测

- x86 的百万笔刷用例先后出现线程创建错误 8 和内存分配失败。为测试程序启用与编辑器相同的地址空间选项，用完即释放独立解析结果。仍检查 1,171,456 个笔刷、追加一个笔刷与三种超限拒绝。两种架构均通过。
- x86 构建目录使用依赖系统 .NET 8 的导入程序，本机缺少该位数的运行时，打开 JMF 失败。改用随包的独立导入程序后，通过原用例。未安装系统组件。
- 光照和密集线框测试原先在 x86 也要求 x64 的显存常驻路径。按现有渲染器的架构条件，保留 x64 缓存断言，增加 x86 逐帧上传检查，继续对照画面。没有修改渲染器。
- 关联图内部复制测试在离屏平台未完成粘贴。首次切回 Windows 时另一个外部修改用例未触发对话框，随后同一组在 x64 原生环境连续四轮通过，x86 原生环境也通过。未证实偶发失败的根因。

## 复现

分别在 MSVC 的 x64 和 x86 开发环境中配置对应的 Qt、Vulkan 头文件、qsb 和 GoogleTest。使用独立的 `build_release` 子目录。下面以 x64 为例，签名清单与两个 ZIP 放在同一目录。桌面测试使用 Qt Windows 插件，复制整链的测试另设 `QT_QPA_PLATFORM=offscreen`。x86 的 JMF 测试在自带运行环境的便携副本中复跑。

```powershell
$b = 'build_release/publish-beta25/x64'
cmake --build $b --target gams gams_tests gams_ui_tests gams_update_tests -j 5
& "$b/gams_tests.exe" '--gtest_filter=TutorialReading.*:Fgd.*:MapDraft.*:MapCopy.*:MapDocument.*:EntityIndex.*:Bsp.*:VulkanMesh.*:DraftHistory.*:SelectedBrush.*'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EntityGraphCopy.*:VulkanPreview.ResidentLighting*:VulkanFaceSelection.WireDenseMask*:ViewPerformance.VulkanIdleAndResume'
$env:GAMS_TEST_RELEASE_MANIFEST = (Resolve-Path "$b/../latest.json").Path
& "$b/gams_update_tests.exe"
```

完整过滤条件、各轮 XML、日志和升级结果保留在本机 `build_release/publish-beta25`。签名及发布步骤见[更新说明](../../services/updates/README.md)。

## 未验证

x86 运行环境未提供 Vulkan 光线查询设备，对应硬件阴影测试跳过，x64 同项通过。未在原生 32 位 Windows、真实地图、游戏或 HLDS 上验证。本轮未估算性能收益。
