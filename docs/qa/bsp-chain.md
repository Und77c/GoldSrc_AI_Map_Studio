# BSP 右键复制整条关联链到 MAP · 2026-12-23

右键点 3D 视图中的实体、名称或实体报告中的条目，选择「复制整条关联链到 MAP」。查看状态栏的复制数量后，切回 MAP 按 Ctrl+V 原位粘贴。按 Ctrl+Z 整组撤销。不需要打开关联图。

![BSP 右键菜单](bsp-chain.png)

按住 Ctrl 多选，再右键点选区内的实体，即可取多条链的并集。Ctrl+C 和「复制实体到 MAP」仍然只复制选区。未找到上下游的实体会单独复制。

## 处理范围

[右键菜单](../../apps/desktop/entity_browser.cpp)只把可见选中的非世界实体作为起点。执行整链命令时，复用[关联图数据](../../apps/desktop/entity_graph.cpp)沿直接、间接上下游查找，包含被报告筛选隐藏的实体。循环、重叠链和多次延时触发均按行号去重。写入顺序遵循 BSP 原始实体顺序，保留每个实体内的字段与延时。通过[整组校验](../../apps/desktop/bsp_transfer.cpp)后才写入剪贴板。

## 专项验证环境

提交 `3c8c9b9` 与原有工作区改动。Windows x64、MSVC 2022、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用[合成 BSP、临时 MAP 和隔离设置](../../tests/integration/bsp_transfer.cpp)。测试版与日志保留在独立目录。

## 复现

在 VS 2022 x64 开发环境从项目目录执行。使用新建的 QA 目录，将 `GAMS_LAYOUT_SCREENSHOTS` 指向各组单独的截图目录。第一条测试命令使用 `QT_QPA_PLATFORM=windows`，分别以 `QT_SCALE_FACTOR=1` 和 `1.5` 运行。第二条使用 `QT_QPA_PLATFORM=offscreen` 和缩放 1。Qt offscreen 不支持 Vulkan，该组只检验数据与交互流程。

```powershell
$b = 'build_qa/bsp-chain'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.VulkanRightClick*:BspWorkspace.VulkanBspGraph*:BspWorkspace.SelectedTargetArrows*:BspWorkspace.VulkanLinked*:BspWorkspace.OverlayReport*:BspTransfer.MissingDoorFace*:BspTransfer.DamagedFiles*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.RightClickCopiesWholeChain*:BspWorkspace.BspGraphCopies*:BspWorkspace.OpenActionAddsReadOnlyTab*:BspTransfer.OpenSearchCopy*:BspWorkspace.CopyZeroFace*:BspWorkspace.CopyFiveFace*:BspWorkspace.LocateBrushCopy*'
```

## 实测结果

[配置](../../build_qa/bsp-chain/config.log)、[构建](../../build_qa/bsp-chain/build.log)和[手册资源更新后构建](../../build_qa/bsp-chain/verified.log)均完成。[测试版（已清理）](refine-1224.md#archive-bsp-chain) SHA256 为 `F9DD67968CF4220679A94822846E908829684E5426A1AE07EE2DA412BAB7DCAA`。

| 条件 | 结果 | 记录 |
| --- | --- | --- |
| 原生 Vulkan 窗口，100% | 9/9，3.394 秒 | [日志](../../build_qa/bsp-chain/final100/tests.log)及 [XML](../../build_qa/bsp-chain/final100/tests.xml) |
| 原生 Vulkan 窗口，150% | 9/9，3.490 秒 | [日志](../../build_qa/bsp-chain/scale150/tests.log)及 [XML](../../build_qa/bsp-chain/scale150/tests.xml) |
| 隔离剪贴板，100% | 7/7，0.890 秒 | [日志](../../build_qa/bsp-chain/recheck/tests.log)及 [XML](../../build_qa/bsp-chain/recheck/tests.xml) |

两档缩放复用相同 9 项，共 16 项不同的专项测试。[150% 右键菜单](../../build_qa/bsp-chain/scale150/copy-chain.png)保留在本地测试目录。

[首次隔离测试](../../build_qa/bsp-chain/clipboard/tests.log)通过 6 项。新增用例通过复制检查，切换 MAP 时只设置标签索引，未取得键盘焦点，未发出 Ctrl+V。测试改为激活窗口、点击目标标签，等焦点就绪后发送快捷键。[重新编译测试](../../build_qa/bsp-chain/recheck.log)后 7 项全部通过。

- 从报告中筛选出的定时器右键复制，普通复制只得到定时器。整链得到触发固体、定时器、两个同名灯和循环复位开关，共 5 个。筛选和单选保持不变。
- 同时选中重叠链上的两个实体与另一条链的一个实体，合计得到 7 个，包含激光端点。3D 视口右键改选定时器，复制结果与报告中的五实体链完全相同，未打开关联图。
- 含无效坐标的链报告出错编号，剪贴板仍保存上一次成功的五实体组合。实测 Ctrl+V 粘贴后检查源顺序、固体数量、原坐标、同名目标、重复延时和回路。Ctrl+Z 一次撤销恢复原草稿，BSP 源字节未变化。

## 估算与未验证

未评估性能收益。估算包围框不作为可复制固体。未使用真实地图或用户的系统剪贴板，未启动游戏和 HLDS，未跑全量回归，未打包或发布。

## 清理

保留测试版、运行依赖、截图、构建日志、测试记录、XML 和[逐文件清理清单](../../build_qa/bsp-chain/cleanup.csv)。

按清单核对路径、重解析点、大小和占用，移除本轮 483 个编译中间文件、临时缓存和重复截图。按文件长度实测，目录从 725,198,580 字节降至 100,931,474 字节，共减少 624,267,106 字节（595.35 MiB）。测试版校验值保持一致，报告链接均可读取。
