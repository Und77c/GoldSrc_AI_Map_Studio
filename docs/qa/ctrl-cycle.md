# 3D 视图 · Ctrl＋左键循环选择重合固体

用户更正了鼠标按键。[上轮右键选择改动](ctrl-pick.md)已经撤回。新版只在 3D 选择工具下按 Ctrl＋左键时轮换。普通右键和 Ctrl＋右键均走原菜单逻辑，右键拖动仍能转动视角。

## 方法

- 起点为 `8d95164a8c7c8f0520dab058332994400e5768eb` 和原工作区，[开工状态](../../build_qa/ctrl-cycle/baseline.log)有 77 个已修改文件、41 个未跟踪项，无暂存。[相关差异](../../build_qa/ctrl-cycle/baseline.diff)保留在测试目录。Windows x64、MSVC 2022、Qt 6.8.1、C++20、Ninja Release，RTX 5070，核对实际 Vulkan 渲染器。[本轮测试版（已清理）](refine-1224.md#archive-ctrl-cycle)未打包或发布。
- 在 `MapViewport::pickPerspective` 完成普通遮挡和点实体判断后，`cycleCoincident` 只比较当前射线候选。固体包围盒、面数及整套边界平面须一致，平面比较复用共面裁剪规则。纹理和归属实体可以不同。跳过隐藏辅助固体、隐藏面和完全透明的实体。启用组合时同组只计一次。仅有一个候选时沿用 Ctrl 加减选。
- 以当前选区中已选层为起点，按文档顺序切到下一层，末尾回到第一层。若框选了多个重合层，以其中最后一层为起点，合并为一个当前层。保留其他对象的选择。「当前选择」显示序号和纹理。无需缓存上一次点击或计时。
- 只在临时目录中打开 `F:/Download/arte_drift/src/arte_drift.map` 的副本，4363 个固体。相机从 (-2312,-2272,2240) 沿视线反向退 5200 单位，朝向 (74°,−27°)，水平视野 90°。地图副本视口 660×372，正面 (396,218)、侧面 (316,201)、顶板 (354,153)。[MAP 和原录屏摘要](../../build_qa/ctrl-cycle/source.sha256)。未修改真实地图、运行游戏或编译 BSP。

## 实测

[原代码](../../build_qa/ctrl-cycle/red.log)三项测试均失败。两组墙角点选未切换到 CLIP，三层重合没有层号。[新版](../../build_qa/ctrl-cycle/fixed.log)补充楔形和组合用例后四项通过。[重复 5 轮](../../build_qa/ctrl-cycle/repeatCycle.log)共 20 次通过。

| 场景 | 核验内容 |
|---|---|
| 合成薄墙和 CLIP 层 | 过滤关闭和开启、单层追加和取消、保留其他墙、空白点击、右键菜单和拖动 |
| arte_drift 临时副本 | 顶板 Brush 7 → CLIP Brush 8 → Brush 7，侧面轮换，保留顶板，修订号不变 |
| 三层相同方块 | 连点七次依次为 0、2、4、0、2、4、0，含双击事件。部分共面、后方物体及同包围盒楔形不进入轮换 |
| 组合 | 两块成组的固体与另一块独立固体按两层切换 |

[相关回归](../../build_qa/ctrl-cycle/checkCycle.log)运行 41 项全部通过，含 3 个合成循环测试、2D 框选、右键菜单、3D 点实体、过滤、纹理应用、语言资源，以及旧 OpenGL 偏好下的 Vulkan 主视口和 F5 启动。未测试完整套件、真实鼠标驱动、其他地图或逐像素画面一致性。没有进行性能对比。

## 复测命令

在仓库根目录的 VS 2022 x64 开发者环境运行。见[配置](../../build_qa/ctrl-cycle/config.log)和[最终编译记录](../../build_qa/ctrl-cycle/fixedBuild.log)。

```powershell
cmake -S . -B build_qa/ctrl-cycle -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/ctrl-cycle --target gams_ui_tests gams -j 6
$qa="$PWD\build_qa\ctrl-cycle"
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:GAMS_CTRL_CORNER_MAP="F:/Download/arte_drift/src/arte_drift.map"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=BrushSelection.CtrlLeft*:BrushSelection.DISABLED_CtrlLeftDriftCorner" --gtest_repeat=5
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.CtrlLeft*:BrushSelection.GridMarquee*:BrushSelection.MarqueeToTexture*:SelectionMenu.FourViews*:EditorLayoutTest.MagnifierLeaves*:EditorLayoutTest.Vulkan*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.ClickingVisibleModel*:EditorLayoutTest.PurplePointCube*:EditorLayoutTest.OverlappingGrid*:PointPicking.*:MapEditor.ClipVisibility*:MapEditor.MeasureDistance*:MapEditor.PerspectiveDragsVisible*:MapEditor.PerspectiveKeyboardRotation*:MapEditor.DraggingPointEntities*:VulkanFaceSelection.*:VulkanMixedOverlap.*:VulkanToolTransparency.*:SurfaceProperties.DockedSelectionApply*:EditorLayoutTest.LanguageCatalogsCover*:EditorLayoutTest.LanguageResourcesHave*"
```

## 清理

按[本轮清单](../../build_qa/ctrl-cycle/cleanup.csv)核对编译中间文件和缓存的路径、大小、链接与占用。保留原始日志、复测数据、测试版和运行依赖。

本轮编译器服务器正常退出后，已删除 464 个清单文件，按文件大小合计 534029871 字节（509.29 MiB）。测试目录没有残留 MAP 副本。将 PATH 限制在测试版与系统目录，使用本地 Qt 插件[重跑 4 项循环测试](../../build_qa/ctrl-cycle/local.log)均通过。原 MAP 和录屏 SHA-256 未变。
