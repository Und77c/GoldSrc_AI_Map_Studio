# 框选后切换到纹理应用模式

2026-12-19。起点为 8d95164 和[已有工作区](../../build_qa/tool-select/baseline.log)的 67 个修改、32 个未跟踪项，无暂存差异。保留用户改动。仅构建 Windows x64 测试版，没有打开或改写真图、启动游戏、编译 BSP、打包或发布。

## 录像和复现

QQ20261219-221938.mp4 中，约 7.62 秒普通工具选中 4363 个固体，面板显示 76 FPS。36.01 秒纹理应用模式选中一个 10796.2 × 10796.2 × 160 的固体上的一个面，13 FPS，CPU 渲染 74.37 ms。39.81 秒为 12 FPS、77.78 ms，Vulkan 叠加绘制为零。44.11 秒切到吸取面纹理，100 FPS。视点、选区和对象数有变化，录像只能用于定位症状。此处为 MAP 编辑视口，[HINT 与 VIS](hint-vis.md)所述的 BSP 叶区可见集没有参与。

- [渲染测试](../../tests/integration/walk_gpu.cpp)先在旧实现运行。[基线](../../build_qa/tool-select/before.log)中两个新断言失败，单个大面的 GPU 三角形数为零，选中透明工具纹理时 GPU 叠加绘制也为零。原先只要有选面，就会把红色遮罩交给 CPU 重新采样并合成，还会阻止透明层走 Vulkan。
- [视口](../../apps/desktop/editor_render.cpp)现在用已有顶点颜色分量区分整块高亮和面遮罩。[着色器](../../apps/desktop/brush_vulkan.frag)保留透明孔，在网格和天空着色后混入三分之一红色，再做层间混合。常见框选按已有顺序查找面，乱序多选只排序副本。读回深度后只画方向和角点。[第一轮](../../build_qa/tool-select/first.log)整批中位数降至 20.87 ms。达到 256 个候选面时再按 16 × 16 像素取最远深度，仅在整个覆盖范围都更近时跳过标记，其他情况保留逐点检查。
- [界面测试](../../tests/integration/brush_selection.cpp)用同一小盒子重复 4363 次，框选得到 26178 个面。[旧实现](../../build_qa/tool-select/panel-before.log)仅切换工具就复制整个固体列表。[切换工具](../../apps/desktop/map_editor.cpp)和[同步属性面板](../../apps/desktop/surface_dialog.cpp)改为只读遍历后仍共享同一份数据。预热两次后重选同一区域 12 次，切入面板的同步处理时间中位数 / P95 从 2.14 / 3.19 降至 1.91 / 2.66 ms。此项不含首次打开、排队绘制或实际输入延迟。

## 同路线测量

Ryzen 5 5600X、RTX 5070、Vulkan 1.2、MSVC 19.44、Qt 6.8.1、GoogleTest 1.15.2、Ninja Release。1342 × 736 带阴影纹理，过滤、透明工具纹理、实体透明、点选编号及连线开启。程序构造 4371 块固体，含 10796 × 10796 的正面、前方一块 HINT 和后方 4369 个小盒子，另有 209 个点实体。固定相机位置，重复相同的水平和俯仰转动。此布局刻意压力测试被大面挡住的选区，不能代表所有面都可见的情况。

每组预热 4 帧，记录 24 帧。下表单位为 ms，取中间两项均值及第 23 项。计时为同步离屏 renderMapGpu 含读回，另计中心 pickMapSurface。日志中 tool 行依次为模式、帧序号、渲染与点选纳秒、叠加数、三角形数、采样点红蓝通道。

| 场景 | 渲染中位数 前 → 后 | 渲染 P95 前 → 后 | 点选中位数 前 → 后 | 点选 P95 前 → 后 |
|---|---:|---:|---:|---:|
| 普通工具整批选择 | 5.48 → 5.43 | 6.01 → 6.30 | 0.130 → 0.141 | 0.171 → 0.326 |
| 纹理工具空选面 | 5.20 → 5.19 | 6.30 → 6.05 | 0.139 → 0.136 | 0.379 → 0.236 |
| 选一个大面 | 44.43 → 5.23 | 49.90 → 6.06 | 0.074 → 0.132 | 0.226 → 0.174 |
| 同面隐藏遮罩 | 16.44 → 5.29 | 17.54 → 6.02 | 0.079 → 0.135 | 0.094 → 0.315 |
| 4371 块全部转为选面 | 178.94 → 7.22 | 184.49 → 8.57 | 0.077 → 0.059 | 0.122 → 0.081 |

[最终测量](../../build_qa/tool-select/tiles.log)、[复测一](../../build_qa/tool-select/repeat1.log)、[复测二](../../build_qa/tool-select/repeat2.log)专项各 6/6 通过。整批渲染中位数为 7.22、7.63、6.65 ms，单面为 5.23、5.29、4.81 ms。普通选择渲染没有明显收益，单面和隐藏遮罩的点选中位数略增。没有测量真实地图、实机输入到显示的帧间隔、其他显卡或首次打开大面板的延迟。光照预览、非原生天空和部分透明模型仍可能走原合成路径。未估算实图 FPS。

## 复测命令

在 VS 2022 x64 开发 PowerShell 中从项目根目录运行。下例使用新目录，原始测量的构建目录为 build_qa/tool-select。

```powershell
$qa = "$PWD/build_qa/tool-select-repro"
New-Item -ItemType Directory $qa
$env:TEMP = $env:TMP = $qa
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 8
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanFaceSelection.*:BrushSelection.DISABLED_MarqueeToolPanelTiming:BrushSelection.MarqueeToTextureApplicationSelectsAndEditsEveryFace"
& "$qa/gams_ui_tests.exe" "--gtest_filter=VulkanFaceSelection.*:VulkanToolTransparency.*:VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.ClassicCommandBarChanges*:EditorLayoutTest.MapToolPictograms*:CommandBarGeometry.*:SurfaceProperties.*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanStaticSelection*:BspTransfer.VulkanTextureToggle*:BspTransfer.VulkanPreviewRenders*:ViewPerformance.*Sprite*:ViewPerformance.*Marker*:VulkanWalls.*:*SurfacePick*:*PickSurface*:EditorMaterials.*:VulkanCoplanar.*:VulkanPreview.*:ViewPerformance.VulkanLocalBrush*:ViewPerformance.VulkanPatch*:ViewPerformance.LargeStaticCache*:ViewPerformance.VulkanSelectionCoalesces*:VulkanMixedOverlap.*:BrushSelection.*Marquee*"
```

## 验收与保留项

[首次回归](../../build_qa/tool-select/regression.log) 225/226。WalkEntities.F5OpensWithEOrTouchAndWalksThroughWithoutBuild 在 3500 ms 等待内没有通过门，X 为 -20.03125。[单项复测](../../build_qa/tool-select/door.log)和[同版本整组复测](../../build_qa/tool-select/recheck.log)均通过，后者 226/226。未修改 F5 开门逻辑，间歇超时的原因未确认。专项与回归有交集，回归默认跳过禁用项。

覆盖旧 OpenGL 设置下 MAP 和 F5 仍用 Vulkan、BSP 浏览和点选、半透明标记、遮罩孔、角点与 UV 箭头、遮挡、逆序选面、纹理面板、框选全部面后应用及撤销。保留[测试版（已清理）](refine-1224.md#archive-tool-select)、测试程序、运行依赖及测量记录。

按[清单](../../build_qa/tool-select/cleanup.csv)逐个核验并删除 461 个本轮编译中间文件和缓存。已确认删除的文件长度合计 529,031,110 字节（504.52 MiB）。测试版目录未发现 OpenGL 模块。清理后不添加开发环境 PATH，重新运行[六项专项测试](../../build_qa/tool-select/clean.log)，全部通过。
