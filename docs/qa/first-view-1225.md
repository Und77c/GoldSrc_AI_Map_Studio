# 大地图首次显示与渐进加载 · 2026-12-25

## 测量结果

以保留用户改动和第一轮优化的工作区为基线。测试使用 297,880 个固体。下表单位均为毫秒，每格依次为中位数和 P95。分位数按升序取第 ⌈0.95n⌉ 项，只有五次打开时 P95 即最慢一次。

| 指标 | 每版样本数 | 优化前 | 优化后 |
|---|---:|---:|---:|
| 文件读取、解析和摘要 | 5 | 1559.902 / 1569.676 | 488.617 / 490.707 |
| 草稿与网格准备 | 5 | 392.190 / 420.234 | 412.610 / 417.658 |
| 调用打开到返回 | 5 | 2180.037 / 2202.082 | 1043.379 / 1059.873 |
| 返回到第一幅 3D 画面 | 5 | 308.746 / 330.251 | 50.783 / 61.732 |
| 返回到完整 3D 画面 | 5 | 308.746 / 330.251 | 324.807 / 346.943 |
| **开始打开到第一幅 3D 画面** | 5 | **2488.784 / 2532.333** | **1075.729 / 1121.605** |
| **开始打开到完整 3D 画面** | 5 | **2488.784 / 2532.333** | **1365.388 / 1394.974** |
| 各二维窗格首次完整绘制 | 15 | 13.879 / 15.107 | 13.730 / 20.148 |
| 转动视角时绘制间隔 | 155 | 0.496 / 0.663 | 0.486 / 0.659 |
| 中心点选返回 | 40 | 0.0420 / 0.369 | 0.0425 / 0.339 |

从调用打开到第一幅 3D 画面，基线直接出全图，新版先出近景。完整 3D 时间单独比较，未把预览当作加载完成。每个时点逐轮计算后再取中位数，各行不直接相加。帧间隔为 Qt 绘制事件起点之差，点选从派发鼠标点击到选择返回，均在完整画面后测量。它们无法代表显示器实际刷新率或物理输入到屏幕亮起的延迟。

首次显示总等待减少 56.8%，完整 3D 总等待减少 45.1%，读取解析减少 68.7%。主要收益来自读取和少扫一次材质。仍有约一秒用于准备完整文档和网格，随后才分阶段绘制。打开返回后，补齐完整 3D 的中位耗时增加 16.1 毫秒。网格准备中位数增加 20.4 毫秒，二维完整绘制 P95 增加 5.0 毫秒。帧间隔和点选中位数差异很小，不据此推断日常编辑提速。

## 触发条件、修改与检查

- `MapDocument::read` 在首次文件读取中顺序解析大量相互独立的固体。[原始日志](../../build_qa/first-view-1225/red.log)中读取解析约 1.57 秒。现仅在 64 位大文件首组固体尝试最多八路并行。分段保持绝对偏移，遇到跨段注释、异常结构或局部预算不足会回到原位置串行读取。保留文件大小和总节点限制。对比内存解析的原字节、诊断、跨度、纹理坐标和几何数据，覆盖 BOM、CRLF、假花括号、截断、多实体及预算耗尽。
- `MapViewport::openingScene` 在支持的 Vulkan 直接呈现路径先绘制视锥内至多 2,048 个最近固体，保持原顺序。后台根据完整快照计算共面遮挡。镜头变化只重选近景。主线程接收前校验场景、纹理、隐藏组、遮罩和工具纹理。预览不写入点选帧或修改原文。测试检查了预览先于完整帧、准备好的结果已交给渲染器、无遗漏固体、原文与修订号不变。未独立统计裁切函数内部每个分支的执行次数。
- 在[只加了 3D 预览的试跑](../../build_qa/first-view-1225/first.log)中，第一块二维窗格绘制耗时 139.1 毫秒，等待尚未完成的投影。现在 `prepareGridWire` 监听各自任务，首次绘制可先抽样画至多 1,024 个框，结果就绪后独立请求重画。测试截图按完整投影绘制。包围盒索引预留容量。
- `MapEditor::refreshMaterialImages` 在打开地图、安装 WAD 时重复遍历面统计用量。[加计数的中间版](../../build_qa/first-view-1225/count.log)中从大图的 worker parse 到 load read 之间出现两次 material scan。[当前版本](../../build_qa/first-view-1225/reuse.log)中仅一次。缓存按文档 ID 与内容摘要匹配，仅复用数量，纹理包变化仍刷新图像。[切图测试](../../build_qa/first-view-1225/swap.xml)使用 105,880 个固体，在预览中转动镜头并换成单固体地图，确认新的统计、文档和 Vulkan 画面状态，旧计算没有被接纳。

## 可复现实验

- 基线提交 `cdc7f4cd69f54e43f2f52eaa5c4707f1b2e1481f`，无暂存，已有 27 个文件修改和 6 个未跟踪文件，见[工作区清单](../../build_qa/first-view-1225/baseline.txt)。旧程序含同一计时探针，后续新增的扫描计数和切图检查位于计时区间外或单独运行。旧版没有预览和复用标志，所以每次恰有三个预期断言失败。脚本检查失败位置，仍要求计时、点选、截图、设备等检查有效。旧版的失败记录不计入新版通过项。
- Windows x64，Ryzen 5 5600X，32 GB，GeForce RTX 5070，Qt 6.8.1，MSVC 2022 Release，C++20，Ninja。保留旧 OpenGL 设置，实测 XML 报告 Vulkan 且直接呈现。使用 1600 × 940 窗口、100% 缩放、500 × 322 相机窗格、四视图、纹理模式和原生像素，开启静态及大型缓存、空间剔除和纹理合批，关闭限帧。仅用生成的地形、路面、柱阵、出生点与 GRID 纹理。生成文件与窗口预热在计时前完成，未清操作系统磁盘缓存。
- 每次用独立进程打开相同合成地图。沿用打开时自动取景，稳定后保存四视图，再从 (-5920, 0, 64) 开始，每步沿 X 移 2、偏航增加 0.25°，俯仰 -35°，视场 85°，连续 32 次重画、8 次中心点击并取消选择。按旧新、新旧、新旧、旧新、旧新顺序交替执行。[运行次序与时间](../../build_qa/first-view-1225/compare.log)、[统计与截图哈希](../../build_qa/first-view-1225/results.txt)、[原版日志](../../build_qa/first-view-1225/old1.log)、[新版日志](../../build_qa/first-view-1225/new1.log)、[原版相机截图](../../build_qa/first-view-1225/old1/cameraView.png)、[新版相机截图](../../build_qa/first-view-1225/new1/cameraView.png)。其余原始日志、XML 和四窗格图片按 old1 至 old5、new1 至 new5 保留在同一目录。
- 仅构建隔离的 [QA 主程序](../../build_qa/first-view-1225/gams.exe)及专项测试。[构建脚本](../../build_qa/first-view-1225/build.cmd)配合 [CMake 测试范围](../../build_qa/first-view-1225/focus.cmake) 和 [运行环境](../../build_qa/first-view-1225/test.ps1)。[对照脚本](../../build_qa/first-view-1225/compare.ps1)需要从保留第一轮改动的原工作区构建基线测试程序 before.exe。该临时副本已列入清理范围。[统计脚本](../../build_qa/first-view-1225/results.py)可直接复算保留的日志和图片。

```powershell
$d='build_qa/first-view-1225'
New-Item -ItemType Directory -Force "$d/tmp" | Out-Null
& "$d/build.cmd" gams_tests gams_ui_tests gams
& "$d/gams_tests.exe" '--gtest_filter=MapDocument.LargeFileBrushRunsMatchSerialOffsetsAndDamage:MapDocument.MissingFileAndOversizedStructureAreErrors:MapDocument.BlockCommentsShieldStructuralCharacters:MapDocument.LargeBrushFacesHaveBoundedHeadroomOnReadAndAppend:MapDocument.ReopensExactBytesAfterWritingSeparateTestCopy'
pwsh -NoProfile -File "$d/test.ps1" focused 'EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.TexturedWalkReusesWorldAndHonoursCacheSwitch:ViewPerformance.VulkanParallelOverlapPreservesCutsAcrossWorkerBoundaries:ViewPerformance.VulkanMovingSolidsRetainDistantOverlapCuts:ViewPerformance.VulkanMovingSolidsInGroupedLeavesMatchSingleLeaves:ViewPerformance.VulkanGroupPatchKeepsSelectionAndNeighbours:VulkanPreview.DenseShadedWorldReusesGeometryDuringFastMotion:VulkanLifetime.DiscardDocumentReleasesPendingAndRenderedTextures:Desktop.PackedWadInProjectRootLoadsOnFirstOpen'
$env:GAMS_LOAD_TRACE=1
$env:QT_FORCE_STDERR_LOGGING=1
$env:GAMS_FIRST_ROWS=300
pwsh -NoProfile -File "$d/test.ps1" reuse ViewPerformance.ProgressiveMapOpen
$env:GAMS_FIRST_ROWS=0
$env:GAMS_FIRST_REPLACE=1
pwsh -NoProfile -File "$d/test.ps1" swap ViewPerformance.ProgressiveMapOpen
Remove-Item Env:GAMS_FIRST_REPLACE
# 原始对照使用 pwsh -NoProfile -File "$d/compare.ps1"
python "$d/results.py"
Start-Process "$d/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 专项验收与边界

新版[读取测试](../../build_qa/first-view-1225/parser.xml) 5/5、[视口与纹理测试](../../build_qa/first-view-1225/focused.xml) 11/11、[渐进打开](../../build_qa/first-view-1225/new1.xml)和切图两个场景均通过。5 次新版对照中每次三个二维窗格都先显示抽样，取完整投影时均已就绪。两版共 40 张完整截图逐视图 SHA-256 一致，80 次点击均选中固体 297819。旧 OpenGL 配置下的 MAP 与 F5 专项通过。[启动测试](../../build_qa/first-view-1225/smoke.txt)退出码为 0，测试目录内没有文件名含 OpenGL 的模块。

没有估算真实地图收益。没有测真实地图、冷盘首次启动、x86、不同 GPU、带大量独特材质的场景、峰值内存或连续快速换很多张图。未抓取临时预览的独立屏幕像素，预览允许短暂缺少远景。完整 3D 时点不包含所有二维窗格最终重绘。未运行全量回归、游戏或 HLDS，未打包或发布。

## 清理

保存原始测量、日志、截图、构建脚本、当前测试版和依赖。按[本轮清单](../../build_qa/first-view-1225/cleanup-plan.csv)核对路径、文件大小和占用状态，按明确路径删除临时副本、编译中间文件与缓存。[删除后复核](../../build_qa/first-view-1225/cleanup.csv)确认 434 个文件已不存在，按清理前文件长度合计释放 549,159,234 字节（523.72 MiB）。没有遗留合成 MAP。统计脚本复算成功，[清理后启动](../../build_qa/first-view-1225/post-smoke.txt)退出码为 0。
