# BSP 右键打开关联图 · 2026-12-23

在 3D 视图中右键点实体、名称或中心小方块，或在实体报告中右键点一行，选「实体关联图…」。关联图会将该实体放在中央，左右两侧分别显示上游和下游。关闭图后可继续浏览。要把镜头移到实体处，可双击卡片或点「在地图中定位」。

![BSP 右键菜单](bsp-graph-menu.png)

![关联图聚焦定时器及其上下游](bsp-graph-focus.png)

- [右键菜单](../../apps/desktop/entity_browser.cpp)沿用选区规则。多选时直接传入命中成员的 BSP 行号。右键点视图空白处时优先使用当前选中的行。
- [关联图](../../apps/desktop/entity_graph.cpp)按编号聚焦，重名实体仍能区分。只显示有关联的实体。右键点没有上下游的实体会提示编号与「无关联」，从工具栏仍可打开总览。
- 复用原有只读关联图，保留图内复制到 MAP、保存到仓库和地图定位操作。报告中的 worldspawn 仍只提供查看属性。

## 专项验证

基于提交 `3c8c9b9` 和工作区已有改动。Windows x64、MSVC 2022、C++20、Qt 6 Widgets、Ninja Release、GoogleTest 1.15.2。使用[合成 BSP 测试](../../tests/integration/bsp_transfer.cpp)和临时目录。

## 复现

在 VS 2022 x64 开发环境从项目根目录运行。使用独立的空 QA 目录，设置本机 Qt 的 bin 和 plugins 路径，TEMP 和 TMP 指向该目录内的 tmp。每组设置独立的 `GAMS_LAYOUT_SCREENSHOTS` 截图目录和 `--gtest_output=xml:结果文件路径`。Windows 组分别将 `QT_SCALE_FACTOR` 设为 1 和 1.5。隔离剪贴板组用 1，只验证交互和复制数据。

```powershell
$b = 'build_qa/bsp-graph-menu'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
cmake --build $b -j 6 --target gams gams_ui_tests
$env:QT_QPA_PLATFORM='windows'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.VulkanRightClickGraphFocusesHitInViewAndReportWithoutMovingCamera:BspWorkspace.VulkanBspGraphOpensLinkedOverviewAndFocusFromReport:BspWorkspace.VulkanRightClickPropertiesRevealsReportAndKeepsOtherSelections:BspWorkspace.VulkanRightClickSavesSelectionChainAndIsolatedEntityWithoutGraph:BspWorkspace.VulkanBspSpeedAffectsWasdVerticalAndBoostAcrossBrowsersAndDragSkipsMenu:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings'
$env:QT_QPA_PLATFORM='offscreen'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.RightClickCopiesWholeChainFromViewAndReportToMapWithoutGraph:BspWorkspace.BspGraphCopiesSelectionAndTimedChainToMapWithoutEditingSource'
```

[配置日志](../../build_qa/bsp-graph-menu/config.log) · [初次构建](../../build_qa/bsp-graph-menu/build.log) · [最终构建](../../build_qa/bsp-graph-menu/verified.log)

## 实测结果

| 环境 | 通过 | 记录 |
| --- | --- | --- |
| Windows 100% | 7/7 | [日志](../../build_qa/bsp-graph-menu/final100/tests.log) · [XML](../../build_qa/bsp-graph-menu/final100/tests.xml) |
| Windows 150% | 7/7 | [日志](../../build_qa/bsp-graph-menu/scale150/tests.log) · [XML](../../build_qa/bsp-graph-menu/scale150/tests.xml) |
| Qt offscreen 隔离剪贴板 | 2/2 | [日志](../../build_qa/bsp-graph-menu/clipboard/tests.log) · [XML](../../build_qa/bsp-graph-menu/clipboard/tests.xml) |

- 原生窗口确认 Vulkan 成功出帧。报告当前行为 #1，多选中右键点 3D 名称 #2 后中心卡片为 #2，左右侧可见。列表只显示两盏同名灯时右键点 #4，确认中心卡片和下拉框均为 #4，原当前行仍为 #3，筛选和多选保留。空白处菜单聚焦 #3。孤立的 #5 显示「无关联」。镜头位置、水平角和源 BSP 字节保持不变。
- 检查了工具栏关联总览、右键属性和保存、右键拖动转向、旧 OpenGL 设置下主视口仍选择 Vulkan，以及语言资源和手册链接。150% 下主窗口高度按屏幕可用空间调整，截图中的菜单和关联图按钮可见。
- 离屏组验证右键与图内复制。该平台无法初始化 Vulkan，未用于渲染验证。未做性能估算，未使用真实地图或启动游戏，未运行全量回归或打包发布。

[测试版](../../build_qa/bsp-graph-menu/gams.exe) SHA-256 为 `A2636DF2E0764B9B648D7EBBAA636924B601300CA16E38A784CBDE03C18D990E`。

## 清理

保留本轮测试版、运行依赖、截图、日志、XML 和[逐文件清单](../../build_qa/bsp-graph-menu/cleanup.csv)。

逐项核对路径、重解析点、大小和占用后，移除 486 个编译中间文件、缓存和重复截图。按文件长度实测，QA 目录从 726,429,850 字节减至 100,918,135 字节，共减少 625,511,715 字节（596.53 MiB）。清单无残留，测试版哈希未变。
