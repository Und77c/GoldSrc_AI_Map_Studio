# 桌面视口回归

## 大场景与纹理浏览

主视口与 F5 均使用 Vulkan。F5 在 CPU 上按空间范围筛掉不可能遮光的笔刷，点光源查到遮挡即可停止。日光和反射仍取最近的面，同距离时按原文档顺序判断。硬件光追分批提交更多采样，同尺寸的光照贴图直接更新像素。

单个实体含至少 512 个笔刷时可分段并行建网格，合并后保留原编号和遗漏计数。正交视图用四条边绘制轴对齐盒子的外框。模型目录的规范路径仅在当前刷新或预载中复用，下一轮重新检查文件和目录。

纹理库按配置顺序合并读取结果。每组至多 4 包、合计至多 64 MiB，超出分组大小的单包独立读取。图库按名称忽略大小写排序和筛选，复用同一字体下的名称宽度。绘制暂停 35 ms 后尝试预读后续 32 项涉及的 WAD，单次最多 64 MiB。预读只在摘要匹配且目录仍有效时写入原有的 256 MiB 快照缓存。快速连续滚动仍可能同步读包。

合成场景、只读纹理测试及限制见[浏览性能记录](../../docs/qa/browse-performance-2026-12-12.md)。

## 大批量纹理

游戏配置页批量添加 WAD 时只选中最后一个新增包，全部重复时保留当前选择。Vulkan 在新一帧开始时检查上一帧的颜色纹理和光照贴图。缓存超过 128 MiB 时，先释放上一帧没有绘制的贴图，仍然超限时继续释放至预算以内。几何缓存保存了贴图编号，淘汰后会重建。改变过滤方式时仍清空缓存。

此预算只约束跨帧保留的贴图数据。单帧需要更多纹理时仍可上传，持续超限会产生部分重复上传。`WalkGpu::textureStats()` 可核对实际上传次数。[合成回归和只读 WAD 压测](../../docs/qa/wad-performance-2026-12-12.md)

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
