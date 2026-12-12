# 桌面视口回归

## 编号组显示

[Ctrl+1 操作动图](../../docs/media/overview/ctrl-1.gif) 使用 `EditorLayers.NumberedGroupsRecallMixedRegionsAppendAndRestoreVisibility` 的双房间合成样例。将 `GAMS_LAYOUT_SCREENSHOTS` 指向已创建的空目录后运行该用例，可获取顶视图和透视图的各步截图。`selected`、`stored`、`focus1` 和 `exit1` 分别对应框选完成、加入组 1、只显示组 1 和恢复原视图。

## 运行环境与测试

Windows 下 CTest 为 `desktop_start` 和 `desktop_workflow` 使用 Qt 的 `windows` 平台插件。请在支持 Vulkan 的桌面会话中运行。主构建保持 `GAMS_VIEWPORT_LAB=OFF`。

Vulkan 后端由纹理表持有对象，待上传列表只保存稳定地址。首帧前释放时，用队尾元素补位并更新下标，再销毁纹理。已提交的纹理不会再次入队。`BrushBackend::textureStats()` 返回后端存活纹理数、待提交数和累计入批次数，不能据此推算驱动显存。

- `VulkanLifetime.*` 检查释放、交替换色、复绘和上传次数。
- `WalkEntities.FullStepAcrossThinWallsMatchesNearestIndividualContact` 比较双向高速运动和逐个盒体的解析接触位置。
- `EditorLayoutTest.FixedCameraViewportBenchmark` 从 `GAMS_SYNTHETIC_VIEW_BENCHMARK` 读取合成 MAP 路径。可用 `GAMS_VIEW_BENCHMARK_IMAGE` 指定截图。计时包含 720 次重绘和 100 次同步鼠标点选，点选不含其后的重绘。

## Vulkan 按需读回

GPU 每帧照常做深度测试。`editor_render.cpp` 在提交绘制后判断 CPU 是否还要叠加玻璃、连线、可见标记等内容。没有这些工作时，传给 `WalkGpu::resolve` 的深度列表为空，Vulkan 跳过深度读回。需要点选但没有 GPU 模型绘制时，先将实体编号图清零，后续由 CPU 标记写入可见编号。

只取颜色时，背景在绘制前清好，返回的 `QImage` 接管 BGRA8 数据，最后一个共享副本释放时回收。调用方应使用返回的图像，不能跨帧缓存像素地址。`WalkGpu::lastReadbackBytes()` 记录本帧 QRhi 返回的数据总字节数，不代表显存占用。

`VulkanReadback.*` 检查读回切换、遮挡、编号清零、缩放和旧帧寿命。计时用例默认关闭，复测方法见[本轮 Vulkan 实测](../../docs/qa/vulkan-readback-2026-12-12.md)。
