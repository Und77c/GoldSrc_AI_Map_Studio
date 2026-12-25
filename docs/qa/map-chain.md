# MAP 编辑器右键复制关联链与保存实体 · 2026-12-23

在 2D 或 3D 视图中用选择工具右键点实体，可直接执行下列操作。

- 「复制整条关联链」会沿上下游找到所有相连实体。在目标 MAP 按 Ctrl+V，单击网格放置。每次粘贴会分配新的目标名并同步更新链内引用。Ctrl+Shift+V 可指定偏移，一次放置一组，避免多组共用名字。每组可单独撤销。
- 「保存到实体仓库…」默认只保存所选实体。选「保存整条关联链」，核对成员和预览，命名后保存至「我的组合」。如果直接关联的范围与整条链不同，还能只添加直接关联的实体。灰色的未包含项不会写入组合。

![MAP 右键菜单](map-chain.png)

![整条关联链的保存预览](map-chain-save.png)

[选区处理](../../apps/desktop/map_editor.cpp)按点实体和固体所属实体取并集。跳过世界固体，多块固体组成的门作为一个完整实体处理。选择命令后才调用[关联图的上下游查找](../../apps/desktop/entity_graph.cpp)，不创建关联图窗口。保存复用仓库对话框，复制使用独立的 MAP 剪贴板格式，粘贴时按[关联图规则](../../apps/desktop/entity_graph_copy.cpp)重写引用。Ctrl+C 仍使用普通复制，BSP 原位粘贴保持原有流程。

## 专项验证

基于提交 `3c8c9b9` 及原有工作区。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、C++20、Ninja Release、GoogleTest 1.15.2。使用[合成 MAP、临时仓库和模拟鼠标键盘](../../tests/integration/entity_graph_create.cpp)。测试涉及写剪贴板时使用 Qt offscreen 隔离剪贴板，该平台不验证 Vulkan。原生界面在 Windows 平台检查。

在 VS 2022 x64 开发环境从项目根目录运行，临时文件放在本轮 QA 目录的 tmp 下。复现请使用独立的空目录，设置 `GAMS_LAYOUT_SCREENSHOTS` 为各轮截图目录。下列原生组分别设置 `QT_SCALE_FACTOR` 为 1 和 1.5，离屏组为 1。

```powershell
$b = 'build_qa/map-chain'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
cmake --build $b -j 6 --target gams gams_ui_tests
$env:QT_QPA_PLATFORM='windows'
& "$b/gams_ui_tests.exe" '--gtest_filter=MapEntityChain.RightClickDoorSavesWholeChainWithoutGraphAndSkipsWorld:EntityGraphSave.*:EntityGraphSaveCore.*:EntityGraphSaveLibrary.*:EntityGraphCopyCore.*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EntityGraphCopy.CtrlClickCopiesButtonTimerAndWholeDoorInOneStep:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings'
$env:QT_QPA_PLATFORM='offscreen'
& "$b/gams_ui_tests.exe" '--gtest_filter=MapEntityChain.RightClickPointCopiesBothDirectionsAndPastesIndependentChains:BspWorkspace.RightClickCopiesWholeChainFromViewAndReportToMapWithoutGraph:MapEntityChain.StaleMenuCannotReplaceClipboardOrSave'
```

[配置日志](../../build_qa/map-chain/config.log) · [初次构建](../../build_qa/map-chain/build.log) · [最终构建](../../build_qa/map-chain/verified.log)

初次检查时，[保存清单](../../build_qa/map-chain/review/tests.log)将灰色的排除项也算进数量。测试改为逐行核对启用项。[离屏测试](../../build_qa/map-chain/copy1/tests.log)中，旧关联图的快捷键未完成粘贴，MAP 的第二次粘贴也未完成。[焦点检查](../../build_qa/map-chain/copy2/tests.log)确认离屏平台收起弹出菜单后网格失去焦点。MAP 测试在发送快捷键前重新激活窗口并确认网格焦点。[复测](../../build_qa/map-chain/copy3/tests.log)通过。旧关联图的快捷键测试在 Windows 原生界面通过，未验证其在离屏平台的兼容性。

## 实测结果

| 环境 | 结果 | 记录 |
| --- | --- | --- |
| Windows 100% | 9/9 | [日志](../../build_qa/map-chain/final100/tests.log) · [XML](../../build_qa/map-chain/final100/tests.xml) |
| Windows 150% | 9/9 | [日志](../../build_qa/map-chain/scale150/tests.log) · [XML](../../build_qa/map-chain/scale150/tests.xml) |
| 隔离剪贴板 | 3/3 | [日志](../../build_qa/map-chain/clipboard/tests.log) · [XML](../../build_qa/map-chain/clipboard/tests.xml) |

- 3D 右键打开仓库保存窗口。选中门时依次包含 1、2、3 个实体，Vulkan 预览可见。保存结果包括中继器、定时器和门的两块固体。世界固体不显示两条命令，源 MAP 内容不变。
- 2D 右键点定时器，复制上游中继器和下游门，排除无关灯光。连续两次网格粘贴生成不同名称，重复输出和 2.5 秒延时保留。测试还核对混合选区、取消保存不覆盖剪贴板、特殊粘贴、撤销、失效菜单和无效数据。
- 旧 OpenGL 等设置不会改变主视口的 Vulkan 选择。核对了两档缩放的菜单和保存预览。150% 时 Qt 报告主窗口高度按屏幕可用空间调整，截图中的菜单和确认按钮完整。

[测试版（已清理）](refine-1224.md#archive-map-chain) SHA-256 为 `D1E8C16C70DEC49D15392721BD390A7F83E7F25D0499C193C8A39CBA64281189`。

未做性能估算。未使用真实地图，未测试跨进程剪贴板、不同 FGD 的跨项目粘贴或游戏内触发效果。未运行全量回归，未打包发布。

## 清理

保留当前测试版和运行依赖、报告截图、构建与测试日志、XML 以及[逐文件清理清单](../../build_qa/map-chain/cleanup.csv)。

核对路径、重解析点、大小和占用后，删除本轮生成的 502 个中间文件、缓存及重复截图。按文件长度实测，QA 目录从 727,171,970 字节减至 101,705,944 字节，共减少 625,466,026 字节（596.49 MiB）。清单无残留，测试版校验值未变。
