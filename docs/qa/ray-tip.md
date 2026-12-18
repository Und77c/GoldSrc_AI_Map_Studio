# 3D 光追选项的悬停提示

2026-12-18，Windows x64，RTX 5070，Qt 6.8.1，MSVC 2022，Release。以 `604fb60` 加工作区原有改动和上一轮的[硬件光追检查](ray-gate.md)为基线。测试只使用合成房间和独立临时设置。测试版在 `build_qa/ray-tip/gams.exe`。

## 验证方法

`DisabledRayPreviewExplainsHardwareRequirementOnHover` 在编辑器中切到软件绘制模拟无法使用光追的状态。用 Qt Test 移动鼠标到视口下拉列表、「当前视图类型」、「新建独立视图」的灰色光追项，逐个核对浮窗可见、文字为「当前显卡不支持硬件光追」、移到相邻行时浮窗消失。再切换界面语言，核对三个入口的提示。另一个用例对照独立的 Vulkan 设备检查结果，验证渲染器恢复后不会保留过期的提示。

## 复现

在 VS 2022 x64 开发命令行运行，PATH 包含项目 `.deps/bin` 及本地 qsb 所需的 Qt 依赖。

```bat
cmake -S . -B build_qa/ray-tip -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/ray-tip --target gams gams_ui_tests -j 9
cd build_qa\ray-tip
set QT_QPA_PLATFORM=windows
gams_ui_tests.exe --gtest_filter=EditorLayoutTest.DisabledRayPreviewExplainsHardwareRequirementOnHover:EditorLayoutTest.RayPreviewRequiresHardwareAcrossMenusShortcutsAndSavedLayouts:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.ClassicAndIndependentViewsKeepTheirOwnActivePane:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.IndependentRayPreviewReturnsToTraditionalIfDeviceCreationFails:EditorLayoutTest.Language*:BrushReshape.ViewBadgeEdgeHandleAndClipTwoBrushesFromTop
```

另外两组使用 `--gtest_filter=EditorLayoutTest.DisabledRayPreviewExplainsHardwareRequirementOnHover:EditorLayoutTest.RayPreviewRequiresHardwareAcrossMenusShortcutsAndSavedLayouts:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.ClassicAndIndependentViewsKeepTheirOwnActivePane:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings`。测试只在各自的进程中设置环境变量。第一组将 `QT_VULKAN_LIB` 指向经签名验证的系统 Vulkan 加载器临时副本，使 Qt 仍用 Vulkan 绘制，但不能共享光追设备。第二组指定 `QT_VK_PHYSICAL_DEVICE_INDEX=99` 模拟找不到可用设备。

## 限制

没有在真实无光追显卡上测试。提示沿用用户指定文字，驱动或设备初始化失败也会显示同一句。主程序无 OpenGL 入口，未实测 OpenGL 切换。没有测性能或运行全套回归，未打包发布。

## 实测

| 环境 | 通过 | 证据 |
| --- | --- | --- |
| RTX 5070 默认设置 | 12/12 | [窗口、硬件识别、语言和视图切换](results/ray-tip/final-gpu.xml) |
| Vulkan 普通绘制可用，光追设备不可用 | 5/5 | [普通绘制为 Vulkan，光追查询为 false](results/ray-tip/final-raster.xml) |
| 无可用显卡设备 | 5/5 | [软件绘制，光追查询为 false](results/ray-tip/final-no-device.xml) |

首次无设备测试中，鼠标在菜单刚显示时就移动，[一次没等到提示](results/ray-tip/no-device.log)。[重复运行](results/ray-tip/repeat.log)时超时出现在不同的菜单。[先移到正常选项的检查](results/ray-tip/exposed.log)发现菜单窗口已显示时首次移动仍可能未选中该行。调整测试，在正常选项上移动鼠标，等菜单确实响应后再移到禁用项。保留对弹窗实际显示和移走后隐藏的断言。[无设备下连续三次复测](results/ray-tip/ready.log)通过，未改动产品的弹出延时。

[构建摘要](results/ray-tip/build-summary.txt)保留了链接结果和原有编译警告。小样用 Qt Widgets 测试禁用项，最初快速打开下拉列表时未等到提示，改用鼠标点击、等待弹窗后再移动时，下拉项和菜单均显示提示。最终结果以完整应用的 GoogleTest 为准。

## 清理

保留本轮测试版、运行依赖、GoogleTest、[测试记录](results/ray-tip/)和上一轮测试版。

逐个检查路径和文件清单，移除 395 个编译中间文件、临时副本和重复日志，按文件长度合计 526,366,481 字节（501.98 MiB）。保留 Qt 小样源码和完整应用的回归测试。
