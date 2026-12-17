# Vulkan 回归记录

复测环境、版本、轨迹和采样方式见[测试指南](PERFORMANCE_TEST_GUIDE.md)。所有地图操作使用 QA 副本，编辑回归使用合成草稿。没有启动游戏、服务器或替换地图编译器。

## 运行命令

使用测试指南里的 $final、$exe 和 Qt 环境。原生与离屏有交集，不能直接相加。计时和真实 BSP 用例必须按指南另给数据路径。

```powershell
& "$final/gams_tests.exe"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_WIDGETS_RHI = "1"
$env:QT_WIDGETS_RHI_BACKEND = "vulkan"
& $exe "--gtest_filter=ViewPerformance.*:Vulkan*.*:Hardware/BrushRendererTest.*:PointPicking.*:BspTransfer.*:BspWorkspace.*:*VulkanStartsAcrossMaps*:*MainViewport*:*PerformancePanel*:*ClipVisibilityControls*:*FourViewPick*:*WalkFps*:*Slider*:*UndoRedo*"
$env:QT_QPA_PLATFORM = "offscreen"
& $exe "--gtest_filter=BspTransfer.*:BspWorkspace.*:MapImport.*:BrushSelection.*:ComponentTransform.*:MapEditor.*:BrushClipboard.*:BrushReshape.*:BrushCarve.*:SpecialPaste.*:MapEditorTest.*"
```

## 测试结果

|环境|执行|通过|条件跳过|失败|
|---|---:|---:|---:|---:|
|核心 GoogleTest|308|304|4|0|
|Windows 原生 Vulkan、OpenGL 与视口交互|91|83|8|0|
|Qt offscreen 编辑器、导入和选择|233|196|36|1 个基线失败|

核心 4 项跳过涉及真实工具环境。原生跳过的 5 项剪贴板测试在 offscreen 补测，BspRoute 和 EditTiming 单独指定测试副本运行，OpenGL 不适用 Vulkan 光追设备共享。offscreen 不能替代原生 GPU 测试。日志保存在本机 build_qa/vk-perf-final 的 core.log、final-native.log、final-off.log、edit.log 和 build_qa/vk-perf-r1 的 baseline-shape.log、sync-*.log。

## 已实测

|区域|检查与范围|
|---|---|
|空间查询|ViewPerformance.VolumeRayAndFrustumMatchBruteForceAfterRefit 在 1,501 个包围盒上更新 90 次，每次对照逐项射线、盒查询和视锥结果。覆盖大坐标、巨大包围盒、近远面、相机在盒内和边界。这个对照验证树遍历，另外用几何边界断言和实际渲染检查投影。|
|静态场景|LargeStaticCacheAndOrderMatchUnculledAcrossSwitches 使用 8,250 个盒子，超过旧缓存上限。移动相机、切换距离与高亮，逐图对照未剔除路径。检查复用帧几何和纹理上传。|
|增量编辑|IncrementalEditsMatchColdBuild 比较位置、显示组、顶点、材质及纹理偏移。含移动、重涂、撤销、重做、删除。EditTiming 在合成大图单独执行。|
|贴图与模型|VulkanFiltering、VulkanLifetime、VulkanReadback、VulkanToolTransparency 和硬件后端测试覆盖待上传贴图释放、缓存压力、复用、深度、透明重叠、精灵、点实体 ID、窗口缩放、渲染器销毁后保留图像。ClosePointUsesGpuAndKeepsSelectionAndIds 在旧路径上因未提交 GPU 标记失败，改动后通过。|
|Qt 和编辑器|原生窗口做后端切换、F3、距离快捷键与预设、调整窗口、最小化与还原、F5 和四视图点选。离屏补测导入、复制粘贴、变形、编辑和撤销。|
|BSP|核心解析、VIS 行合法性、保留叶、BSP 编辑器复制粘贴、无 VIS 场景和三个真实 BSP 的开关对照。PVS 启用时只过滤世界面。|
|真实相机|静止、短转头、整圈旋转、连续前进、快速上升，额外检查高落差源图和大量模型。详见[对照表](VULKAN_OPTIMIZATION_REPORT.md)。|

## 换图和窗口资源

- [连续运行 30 分 13 秒](../../benchmarks/optimized/soak30.csv) 未崩溃。单个进程载入并关闭 44 张地图，销毁 22 个窗口。每张图约 40 秒转头，间隔中处理事件。首对和末对关窗后的私有字节从 437,587,968 到 463,802,368。第 40 张曾升到 646,885,376，随后两次回落到约 469 和 464 MB。句柄从 1,184 到 1,194。此测试与部分构建及其他测量并发，使用主优化完成后的中间程序，不包含后续的 CPU 编辑缓存、统计补充、组合绑定清理和近标记修正。最终版另跑了两组 20 次快速切换。

- [最终版 20 次换图](../../benchmarks/optimized/switch20.csv) 用一个进程、10 个窗口，每个窗口顺序载入两个场景。首对和末对关窗时进程私有字节分别为 444,088,320 和 637,923,328，第 16 次高达 622,325,760 后第 18 次降回 475,422,720。句柄从 1,218 升到 1,236。另一次[延后约 100 毫秒采样](../../benchmarks/optimized/settled20.csv)仍然增加了 18 个句柄。进程有明显波动，单次末尾峰值不足以认定具体泄漏类型。
- [独立窗口对照](../../benchmarks/comparison/renderer_windows.csv) 用相同原生环境对 reference.exe 和最终 gams_ui_tests.exe 分别运行 EditorLayoutTest.RendererChoiceSwitchesAcrossMapsAndRestoresForWalk，添加 --gtest_repeat=10。每次测试结束读取进程信息。两端都从第 1 次的 1,200 个句柄增至第 10 次的 1,218 个，每次都多 2 个，线程都为 22。原版可复现该趋势。具体所属资源未查清，不能认定为 Vulkan 泄漏，也不能报告完全无泄漏。

## 发现与修正

- 最初的 GPU 时间戳没有包住 QRhi 的延迟命令。增加外部命令边界后复测，舍弃早期计时。
- 固定姿态模型全在视野外时仍需正确处理 ID 目标。保留场景中存在实例的信息并复测原有读回用例。
- 初次增量编译因 MSVC 依赖前缀乱码而混入旧目标文件。修正本机 QA 构建规则，另建独立 Release 目录全量编译。首次编辑计时的路径缺目录层级，修正后复测。
- 原有失败 MapEditor.PerspectiveWireFollowsDragGripsAndAllShapeSettingsUntilEnter 在 tests/integration/map_editor.cpp 第 4141 行期望 12 种形状，实际 11。优化前 reference.exe 和测试版得到同一结果。未更改形状工具或放宽断言。
- 主测试未启用验证层。机器无已注册的 Khronos 验证层。尝试在 QA 目录引用本机已有的验证层，加载器诊断没有确认它被加载。未改系统注册表。**验证层无错误尚未验证**。

## 仍需验证

- 逐帧屏幕呈现及真实输入延迟，原生 1080p，AMD、核显及低显存机，多窗口并发，验证层和每种 GPU 对象的释放。
- 人工指定的室内到室外、最高点俯瞰、快速传送、水下和地图外轨迹。未逐一对 19 类操作执行 15 秒预热及 3×60 秒采样。
- 高频悬停、极大量多选和同时拖动、实体树与贴图浏览器常开、草稿恢复和资源替换过程中并发换图的性能，动画模型重新进入视野的所有姿态，所有边缘拾取。
- F3 逐帧采样与开关已运行，未自动操作系统另存对话框完成导出回读。尚未量化最大化、后台最小化及长时间记录曲线的耗电与内存。
- 未运行全部 UI 测试、真实编译链、游戏、HLDS 或 Godot。未对所有保留功能做全量验收。
