# BSP 右键保存和可调飞行速度 · 2026-12-23

在 BSP 视图或实体报告里右键点实体，选「保存到实体仓库…」。可保存当前实体、Ctrl 多选的一组实体或完整关联链。直接保存使用自动布局。在关联图里保存仍保留卡片布局。

![实体右键菜单](bsp-controls-menu.png)

下图从筛选后仅可见的 multi_manager 出发，选择「保存整条关联链」。清单包含上游 button、当前 relay、下游 lamp 和间接关联的 reset。重复触发和循环引用不增加实体份数。来源 BSP 保持只读。

![整链保存和预览](bsp-controls-chain.png)

在 BSP 工具栏打开「显示选项」。飞行速度默认每秒 320 个地图单位，可输入 16 到 4096，箭头每次调整 32。支持 WASD、Q/E，按住 Shift 加速至 3.75 倍。值写入 `editor/bsp/flightSpeed`，独立浏览器与工作区共享设置，新打开的 BSP 读取最新数值。滚轮移动距离不变。

![速度设置](bsp-controls-speed.png)

## 实测

基线为 `3c8c9b9` 和原工作区改动。Windows x64、MSVC 2022、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用合成 BSP、临时实体仓库及隔离设置。[测试版（已清理）](refine-1224.md#archive-bsp-controls) SHA256 为 `C320114D68220CAE77EA70EA50BF97422D05F541B9AFD4C0F7852244EBCF272A`。

[配置](../../build_qa/bsp-controls/config.log)、[构建](../../build_qa/bsp-controls/build.log)、[增量构建](../../build_qa/bsp-controls/integrate.log)后，[原生窗口](../../build_qa/bsp-controls/review/tests.log) 12 项与[隔离剪贴板](../../build_qa/bsp-controls/copy1/tests.log) 5 项通过。更新手册资源后[最终构建](../../build_qa/bsp-controls/final.log)的结果如下。

| 条件 | 结果 | 记录 |
| --- | --- | --- |
| 原生 Vulkan 窗口，100% | 12/12，6.350 秒 | [日志](../../build_qa/bsp-controls/final100/tests.log)与 [XML](../../build_qa/bsp-controls/final100/tests.xml) |
| 原生 Vulkan 窗口，150% | 12/12，6.841 秒 | [日志](../../build_qa/bsp-controls/scale150/tests.log)与 [XML](../../build_qa/bsp-controls/scale150/tests.xml) |
| Qt offscreen 隔离剪贴板 | 5/5，0.616 秒 | [日志](../../build_qa/bsp-controls/clipboard/tests.log)与 [XML](../../build_qa/bsp-controls/clipboard/tests.xml) |

两档缩放重复同一组，共 17 个不同的专项用例。保留 [150% 速度框](../../build_qa/bsp-controls/scale150/speed.png)和[150% 保存窗口](../../build_qa/bsp-controls/scale150/chain.png)。剪贴板组不检查画面，offscreen 的 Vulkan 初始化提示为预期行为。

- [BSP 集成测试](../../tests/integration/bsp_transfer.cpp)从 3D 名称、实体方块和报告行打开右键菜单，确认直接进入保存窗口，未创建关联图。筛选只显示一个实体时整链保存四个，保留重复延时输出，排除独立实体。视图和列表分别保存所选两个实体，读回字节一致。另存未关联单体成功。检查源 BSP 字节不变。
- 速度设置无效时恢复默认 320。阻塞计时器事件 110 毫秒，松键时按既有 100 毫秒单步上限积分。速度 64 时 W 前进 6.4，速度 640 时 D 和 E 各移动 64，Shift+S 后退 240，误差在 0.1 个地图单位内。独立浏览器重新打开读取 640。拖动转向后释放不打开菜单。
- 同时检查 WASD 原位移动、输入框焦点、显示距离、穿墙选择、原有关联图保存和 BSP 复制。

## 复现

使用 VS 2022 x64 开发环境及新建的独立 QA 目录。设置 `GAMS_LAYOUT_SCREENSHOTS` 为各组已创建的独立目录。第一条测试命令使用 `QT_QPA_PLATFORM=windows`，分别以 `QT_SCALE_FACTOR=1` 和 `1.5` 运行。第二条使用 `QT_QPA_PLATFORM=offscreen`、缩放 1。

```powershell
$b = 'build_qa/bsp-controls'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 6 --target gams gams_ui_tests
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.VulkanRightClick*:BspWorkspace.VulkanBspSpeed*:BspWorkspace.VulkanBspGraph*:BspWorkspace.DirectWasd*:BspWorkspace.OverlayReport*:BspWorkspace.VulkanSingleView*:BspWorkspace.VulkanLabelDistance*:BspWorkspace.SelectedTargetArrows*:BspWorkspace.VulkanLinked*:BspTransfer.VulkanFreeFlightStarts*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.BspGraph*:BspWorkspace.OpenActionAddsReadOnlyTab*:BspTransfer.OpenSearchCopy*:BspWorkspace.CopyZeroFace*'
```

## 估算与未验证

估算的固体边界只用于显示，无法安全还原的固体会阻止整组保存。没有估算性能提升。未使用真实地图、用户仓库、游戏或 HLDS，未运行全量回归，未打包或发布。

## 清理

保留测试版、运行依赖、报告、日志、XML、截图和[清理清单](../../build_qa/bsp-controls/cleanup.csv)。

按清单和允许的文件类型逐项核对路径、大小、重解析点与占用状态，清理本轮编译中间文件、临时缓存和重复截图 501 个。按文件长度实测，独立目录由 727,903,525 字节降至 101,124,509 字节，减少 626,779,016 字节（597.74 MiB）。复核测试版校验值未变，报告链接均可读取。
