# BSP 穿墙连线与关联图复制 · 2026-12-23

在 BSP 浏览中单击实体，直接上下游即使被墙挡住，也会出现标记和箭头。下图的灰色墙后有四个点实体，只有 button、lamp、reset 与选中的 relay 有直接连接。蓝色为上游，金色为下游，绿色为双向。中心小方块可以点选。关闭名称后仍可用方块继续追踪。

![Vulkan 合成墙体实测](bsp-through.png)

点工具栏或「窗口」菜单的「实体关联图」。上游在左边，下游在右边。Ctrl+单击或拖框多选，Ctrl+C 复制。点「复制整条关联链」会沿上下游包含间接关联。关闭图后切回 MAP，按 Ctrl+V 原位粘贴。BSP 保持只读。

![当前实体及上下游](bsp-through-graph.png)

没有选中关联实体时显示[仅含关联实体的总览](bsp-through-overview.png)。[150% 穿墙画面](../../build_qa/bsp-through/check150/through.png)和[150% 关联图](../../build_qa/bsp-through/check150/graph.png)保留在本地测试目录。

## 实现与范围

参考 [bspguy 绘制关联端点时的深度处理](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/src/editor/Editor_draw.cpp#L891-L911)。GAMS 在 BSP 的 Vulkan 画面上绘制箭头。用深度、点实体像素编号和固体自身表面区分普通可见物与被挡住的端点。被挡住时绘制包围框和中心方块，保留墙体与无关实体原有遮挡。隐藏触发区域时不显示对应的三维连线。MAP 仍按原有深度绘制。

视口与图共用目标解析。总览排除 worldspawn、无法解析的动态引用、孤立自引用和无关联实体。图可包含无有效位置的逻辑节点。复制按 BSP 行号去重，以原顺序写入，保留多次延时输出。整组校验通过后才替换剪贴板。

## 专项实测

基于工作区提交 `3c8c9b9` 和既有修改。Windows x64、MSVC 2022、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。仅用合成 BSP、固定测试样例和隔离设置。[测试版（已清理）](refine-1224.md#archive-bsp-through) SHA256 为 `0C398252AF1B04CF1B8BE0082E711D1A4D17F514A895FAEB554A2B20245AE638`。

| 最终条件 | 结果 | 记录 |
| --- | --- | --- |
| Windows 原生窗口，100% | 15/15，7.197 秒 | [日志](../../build_qa/bsp-through/check100/tests.log)和 [XML](../../build_qa/bsp-through/check100/tests.xml) |
| Windows 原生窗口，150% | 15/15，7.807 秒 | [日志](../../build_qa/bsp-through/check150/tests.log)和 [XML](../../build_qa/bsp-through/check150/tests.xml) |
| Qt offscreen 隔离剪贴板 | 6/6，0.765 秒 | [日志](../../build_qa/bsp-through/copycheck/tests.log)和 [XML](../../build_qa/bsp-through/copycheck/tests.xml) |

两种缩放复用同一组用例，共 21 个不同的用例。原生窗口断言 Vulkan 帧，逐项检查墙后箭头和端点颜色、标签命中、关闭名称后点选、切换选区、取消穿墙、无关实体遮挡、总览与聚焦、原 MAP 连线和图编辑。offscreen 不支持 Vulkan，其初始化提示只出现在数据测试组。该组验证单个复制、多选 Ctrl+C、整链去重、无效坐标阻止剪贴板覆盖、跨图粘贴、撤销和源文件字节一致。

[配置](../../build_qa/bsp-through/config.log)和[首次构建](../../build_qa/bsp-through/build.log)记录了 Qt 容器只读谓词编译错误。改成先计算遮挡再过滤后[构建通过](../../build_qa/bsp-through/updated.log)。[初测构建](../../build_qa/bsp-through/focused.log)后，原生 13 项和复制 6 项通过。加入原生关联图开窗、过滤自引用等检查后[复测构建](../../build_qa/bsp-through/review.log)，原生 15 项和复制 6 项通过。更新手册后的[构建](../../build_qa/bsp-through/final.log)在 [100%](../../build_qa/bsp-through/final100/tests.log) 和 [150%](../../build_qa/bsp-through/final150/tests.log) 各有 1 项手册链接检查失败。内置手册无法打开项目外部报告，已改由 README 链接报告。[重新构建](../../build_qa/bsp-through/verified.log)后结果见上表。

## 复现

在项目目录用 VS 2022 x64 开发环境。使用新建的独立 QA 目录。原生窗口设置 `QT_QPA_PLATFORM=windows`，分别用 `QT_SCALE_FACTOR=1` 和 `1.5` 执行第一条测试命令。设置 `GAMS_LAYOUT_SCREENSHOTS` 为各自已创建的截图目录。最后设置 `QT_QPA_PLATFORM=offscreen` 和 `QT_SCALE_FACTOR=1` 执行第二条测试命令。

```powershell
$b = 'build_qa/bsp-through'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 6 --target gams gams_ui_tests
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.VulkanBspGraph*:BspWorkspace.VulkanLabelDistance*:BspWorkspace.VulkanLinked*:BspWorkspace.VulkanLabelsRequire*:BspWorkspace.SelectedTargetArrows*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanSingleView*:BspWorkspace.VulkanNamedLabels*:BspWorkspace.OverlayReport*:TargetLinkSelection.*:EditorLayoutTest.TargetLinkWorld*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.EntityGraphFollowsTimed*:EditorLayoutTest.EntityGraphSearchPaging*:EditorLayoutTest.EntityGraphDragsButton*'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.BspGraph*:BspWorkspace.OpenActionAddsReadOnlyTab*:BspWorkspace.LocateBrushCopy*:BspWorkspace.CopyFiveFace*:BspWorkspace.CopyZeroFace*:BspTransfer.OpenSearchCopy*'
```

## 估算与未验证

包围框用于定位，虚线表示估算范围，不作为固体还原依据。名称最多显示 128 个，重叠时会避让或隐藏。密集场景优先显示中心方块，选区连线沿用 8192 条上限。测试耗时仅为本机记录，未估算性能提升。未验证真实地图、游戏、HLDS 和全量回归，未打包或发布。

## 清理

保留测试版、依赖、日志、XML、截图及[逐文件清单](../../build_qa/bsp-through/cleanup.csv)。

核对独立目录、重解析点和文件占用后，删除本轮编译中间文件、临时缓存与重复截图共 513 个。按文件长度实测，目录从 727,034,149 字节降至 101,579,193 字节，减少 625,454,956 字节（596.48 MiB）。清理后测试版校验值一致，报告所链接的本地文件均可读取。
