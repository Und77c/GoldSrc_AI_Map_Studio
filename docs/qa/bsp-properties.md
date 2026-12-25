# BSP 右键查看实体属性 · 2026-12-23

在 3D 视图右键点实体或名称，或在实体报告中右键点一行，选「实体属性…」。报告会自动展开并加宽。多选时点组内某一项即可查看它，其他选中项保留。点「实体列表」可返回列表。报告里的 worldspawn 只提供查看。

![右键菜单](bsp-properties-menu.png)

面板顶部标明编号、类名和名称。选中字段，下方显示完整值，可选取文字并按 Ctrl+C。重复键保留原顺序和各自的值。双击引用关系条目可查看关联实体。

![属性和引用](bsp-properties-panel.png)

![长参数的完整值](bsp-properties-value.png)

[右键菜单与属性表](../../apps/desktop/entity_browser.cpp)复用现有的只读实体记录。[浮动报告](../../apps/desktop/bsp_report.h)能从隐藏或折叠状态展开。独立浏览窗口如收起了属性列，则恢复该列。右键拖动仍用于转向。

## 专项验证

提交 `3c8c9b9` 和工作区已有改动。Windows x64、Qt 6 Widgets、MSVC 2022、C++20、Ninja Release、GoogleTest 1.15.2。使用[临时合成 BSP](../../tests/integration/bsp_transfer.cpp)。初次验证见[日志](../../build_qa/bsp-properties/review/tests.log)。完善属性值标题、空筛选结果和复制检查后，重新构建测试版并验证。

| 最终测试环境 | 实测通过 | 结果 |
| --- | --- | --- |
| Windows 100% | 8/8 | [日志](../../build_qa/bsp-properties/final100/tests.log) · [XML](../../build_qa/bsp-properties/final100/tests.xml) |
| Windows 150% | 8/8 | [日志](../../build_qa/bsp-properties/scale150/tests.log) · [XML](../../build_qa/bsp-properties/scale150/tests.xml) |
| Qt offscreen 隔离剪贴板 | 2/2 | [日志](../../build_qa/bsp-properties/clipboard/tests.log) · [XML](../../build_qa/bsp-properties/clipboard/tests.xml) |

- 原生界面确认 Vulkan 已输出画面。右键实体名称后，隐藏并折叠的报告重新展开。多选数量、镜头位置和水平角保持不变。核对了重复字段、精度、中文长文本、引用、筛选无结果清空、worldspawn、独立窗口收起的属性列和源 BSP 字节。
- 检查了右键保存、拖动转向、报告筛选与引用跳转、旧 OpenGL 设置不改变主视口的 Vulkan 选择、语言资源和手册链接。
- 离屏检查参数文本复制和原有整链复制到 MAP，只验证交互与数据。未在此环境验证渲染。
- 无性能估算。未验证真实地图、游戏内运行及全量回归。未打包发布。

## 复现

从 VS 2022 x64 开发环境的项目根目录执行。复现时使用新的独立 QA 目录。将 TEMP 和 TMP 指向其中的 tmp 子目录，配置本机 Qt 的 bin 和 plugins 路径。每组使用独立的 `GAMS_LAYOUT_SCREENSHOTS` 截图目录，并传入 `--gtest_output=xml:结果文件路径`。原生组分别设置 `QT_SCALE_FACTOR` 为 1 和 1.5，离屏组使用 1。

```powershell
$b = 'build_qa/bsp-properties'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
cmake --build $b -j 6 --target gams gams_ui_tests
$env:QT_QPA_PLATFORM='windows'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.VulkanRightClickPropertiesRevealsReportAndKeepsOtherSelections:BspWorkspace.StandaloneRightClickPropertiesRestoresCollapsedColumn:BspWorkspace.OverlayReportFiltersPairsAndFollowsTheView:BspWorkspace.VulkanRightClickSavesSelectionChainAndIsolatedEntityWithoutGraph:BspWorkspace.VulkanBspSpeedAffectsWasdVerticalAndBoostAcrossBrowsersAndDragSkipsMenu:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings'
$env:QT_QPA_PLATFORM='offscreen'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.RightClickCopiesWholeChainFromViewAndReportToMapWithoutGraph:BspWorkspace.StandaloneRightClickPropertiesRestoresCollapsedColumn'
```

[配置](../../build_qa/bsp-properties/config.log) · [首次构建](../../build_qa/bsp-properties/build.log) · [最终构建](../../build_qa/bsp-properties/verified.log) · [测试版（已清理）](refine-1224.md#archive-bsp-properties)

测试版 SHA-256 为 `D5BFCE7361F37A88AE1BB818CFA78FD6BF6BB329DC483A2424A54220444DB148`。

## 清理

保留当前测试版、运行依赖、报告截图、日志、XML 和[逐文件清单](../../build_qa/bsp-properties/cleanup.csv)。

在本轮独立 QA 目录中逐项核对路径、大小、重解析点和文件占用，移除 484 个编译中间文件、缓存和重复截图。按文件长度实测，目录从 725,882,466 字节减至 101,184,627 字节，共减少 624,697,839 字节（595.76 MiB）。清单无残留，测试版哈希未变。
