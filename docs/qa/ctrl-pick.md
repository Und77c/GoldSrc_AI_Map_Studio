# 3D 选择工具 · Ctrl＋鼠标右键

> 历史测试记录。用户后续更正为 Ctrl＋左键，本轮右键选择功能已撤回。当前行为与复测见[左键循环选择](ctrl-cycle.md)。

## 现场与复现

- 录屏 `QQ20261220-15757.mp4` 共约 17 秒。约 3.6、5.5 秒光标在左侧深蓝窄墙，约 4.95 秒属性显示正面 `func_group`、Entity 846、Brush 6。组合键由用户确认为 Ctrl＋右键。画面没有逐次输入记录，不能确定每一帧的按钮状态。
- 只读检查 `F:/Download/arte_drift/src/arte_drift.map`，同一处外墙和顶板的编号分别是 5、6、7。每块厚 8 单位，另有相同位置的 CLIP 固体。测试用 6 个合成固体重现相邻窄墙及重合层，另在项目临时目录用原 MAP 的文件副本核对 4363 个固体场景。测试只选取，不保存。未加载录屏的完整外部资源配置。
- 基于 `8d95164a8c7c8f0520dab058332994400e5768eb` 上的工作区，保留 77 个已修改、40 个未跟踪文件，无暂存。参见[开工状态](../../build_qa/ctrl-pick/baseline.log)、[已有相关改动](../../build_qa/ctrl-pick/baseline.diff)、[原 MAP 和录屏摘要](../../build_qa/ctrl-pick/source.sha256)。Windows x64、MSVC 2022、Qt 6.8.1、C++20、Ninja Release，RTX 5070，测试窗口确认 Vulkan。测试视角朝向 (74°, −27°)，水平视野 90°，从墙角沿视线反方向退 5200 单位。复现同一墙角，未取得录屏精确相机参数。
- 先用左键选正面，Ctrl＋右键加侧面，再加顶面，后一次提前松开 Ctrl。接着依次移除正面、顶面、侧面，从空选区选顶面。断言选中数、剩余固体编号、菜单状态和草稿版本。合成图另测点空白。两组均检查右键拖出阈值再回原点松开不切换选区，普通右键仍弹出菜单。

## 原因与改动

`MapViewport::mouseReleaseEvent` 原来忽略右键按下时的 Ctrl 状态。只有少量选中对象时才为菜单定位对象，而且没有追加选择，多选后直接进入菜单。现在 3D 选择工具在右键短按结束时检查按下时的 Ctrl 和文档版本，调用已有的 Ctrl 点选逻辑。右键拖动、普通菜单、纹理应用和 2D 逻辑保持原样。没有修改射线求交、遮挡顺序或地图内容。完全重合的对象仍按现有命中顺序选择，未实现穿透选层。

## 实测结果

| 测试 | 修改前 | 修改后 |
|---|---|---|
| 合成图，450×322 | 追加侧面时打开菜单 | 通过，重复 5/5 |
| 地图副本，660×372 | 追加侧面时打开菜单 | 通过，重复 5/5 |

- [修复前](../../build_qa/ctrl-pick/red.log)与[修复后](../../build_qa/ctrl-pick/fixed.log)点位相同。地图副本中的正面、侧面和顶面分别点击 (396,218)、(316,201) 和 (354,153)，均为 3D 视图内的局部像素。[重复运行](../../build_qa/ctrl-pick/repeat.log)共 10 次均通过。
- [相关回归](../../build_qa/ctrl-pick/regression.log)运行 37 项，全部通过，包含上述合成测试、普通菜单与右键转视角、点实体、过滤、纹理界面、重合面，以及旧 OpenGL 偏好下的 Vulkan 主视口和 F5 漫游启动。
- 未测试真实鼠标驱动、不同屏幕缩放、逐像素画面一致性、其他地图或完整套件。未启动游戏或 HLDS，未执行地图编译。

## 复测命令

仓库根目录，VS 2022 x64 开发者环境。只构建[独立测试版（已清理）](refine-1224.md#archive-ctrl-pick)，未打包发布。见[构建日志](../../build_qa/ctrl-pick/fixedBuild.log)。

```powershell
cmake -S . -B build_qa/ctrl-pick -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/ctrl-pick --target gams_ui_tests gams -j 6
$qa="$PWD\build_qa\ctrl-pick"
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:GAMS_CTRL_CORNER_MAP="F:/Download/arte_drift/src/arte_drift.map"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=BrushSelection.CtrlRight*:BrushSelection.DISABLED_CtrlRightDriftCorner" --gtest_repeat=5
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.CtrlRight*:BrushSelection.GridMarquee*:BrushSelection.MarqueeToTexture*:SelectionMenu.FourViews*:EditorLayoutTest.MagnifierLeaves*:EditorLayoutTest.Vulkan*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.ClickingVisibleModel*:EditorLayoutTest.PurplePointCube*:EditorLayoutTest.OverlappingGrid*:PointPicking.*:MapEditor.ClipVisibility*:MapEditor.MeasureDistance*:MapEditor.PerspectiveDragsVisible*:MapEditor.PerspectiveKeyboardRotation*:MapEditor.DraggingPointEntities*:VulkanFaceSelection.*:VulkanMixedOverlap.*:VulkanToolTransparency.*:SurfaceProperties.DockedSelectionApply*"
```

## 清理

[清理清单](../../build_qa/ctrl-pick/cleanup.csv)仅包含本次测试生成的编译中间文件和缓存。保留测试版、依赖、源码、测试记录及复现步骤。

按清单验证路径、链接、大小和占用。首次清理时，本轮启动的 VB/C# 编译器服务器占用了 14 个缓存文件，待构建结束后用 `dotnet build-server shutdown --vbcscompiler` 正常关闭并复查。共移除 463 个文件，按文件大小合计 533569658 字节（508.85 MiB）。没有残留测试 MAP。清除编译中间文件后，仅使用测试目录和系统路径[再测两组点选](../../build_qa/ctrl-pick/local.log)，均通过。原 MAP 和视频 SHA-256 未变化。
