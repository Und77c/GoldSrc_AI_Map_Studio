# Vulkan 线框与纹理双缓存专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-vk-cache-1221) · [计时与上传量](../../build_qa/vk-cache-1221/summary.csv) · [内存](../../build_qa/vk-cache-1221/memory.csv) · [画面对比](../../build_qa/vk-cache-1221/frames.csv)

## 原因和修改

[上轮压力测试](vk-stress-1221.md)发现，10.6 万个固体的地图来回切换一次，会重复上传约 279 MiB 几何数据。原来一套静态缓冲区每次切换都要重新建立几何、索引和可见范围。

- WalkGpu 现在将静态布局的绘制批次、选区区间、空间索引和工具面一起保留。Vulkan 同步交换顶点、线框索引和顶点页摘要，移动相机后按当前视角重新剔除，切换时重新计算高亮。
- 仅在 64 位 Vulkan MAP 开启大缓存且空间充足时生效。保留的线框缓冲区最多 96 MiB，纹理布局最多 256 MiB。沿用设备本地堆至少 2 GiB、有预算信息时余量至少 512 MiB 的判断。未完整驻留的布局、BSP 和动态绘制不进入双缓存。纹理几何分配失败时先清理备用布局再重试。
- 普通墙体列表和对应的共面裁切结果可以配对。编辑几何、更换材质、修改显示条件、切换文档时沿用完整的缓存键检查，并清除过期布局。清空文档时两套 GPU 资源都释放。旧版 OpenGL 设置仍不会改变 Vulkan 选择。

## 实测

### 实际编辑器窗口

在 35,881 个固体的合成地形上，窗口使用 Vulkan 直接呈现，视口 500 × 322，F5 视口 1004 × 647。每版两次启动，每次 32 次往返。下表单位为毫秒。

| 动作 | 每版次数 | 中位数 前 → 后 | P95 前 → 后 | 最大值 前 → 后 | 超过 50 毫秒 前 → 后 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 切回线框 | 64 | 48.09 → 6.73 | 52.87 → 7.94 | 53.91 → 8.66 | 17 → 0 |
| 切回纹理 | 64 | 96.53 → 6.78 | 104.83 → 7.78 | 108.31 → 8.51 | 64 → 0 |

线框点选调用中位数从 1.07 到 1.16 毫秒，P95 从 1.33 到 1.44 毫秒。此项没有提速。线框旋转间隔中位数两版均约 8.02 毫秒。F5 进入中位数从 40.49 到 35.86 毫秒，每版仅 2 次。新版行走和飞行的绘制间隔 P95 分别为 10.95 和 10.94 毫秒。

### 固定视点

每版样本数按每个动作计。下表为中位数，单位为毫秒，线框和纹理均指同一地图已经绘制过两种模式后的再次切换。

| 合成场景 | 每版次数 | 切回线框 前 → 后 | 切回纹理 前 → 后 |
| --- | ---: | ---: | ---: |
| 1,840 个固体 | 30 | 2.20 → 0.66 | 6.16 → 0.68 |
| 35,881 个固体，每轮重建 | 24 | 43.29 → 0.82 | 89.96 → 0.84 |
| 35,881 个固体，连续切换 | 64 | 40.02 → 0.80 | 90.14 → 0.84 |
| 35,881 个固体，交替分辨率 | 10 | 40.25 → 1.05 | 90.22 → 1.02 |
| 105,880 个固体 | 24 | 119.05 → 0.92 | 278.08 → 0.98 |

超大场景切回线框及纹理上传量分别从 66,650,216 和 225,540,540 字节降到 0。20 次独立进程对照通过。固定视点的 912 对画面 SHA-256、绘制调用数、三角形和线段计数全部相同。窗口组单独检查直接呈现和逐次上传状态。首帧仍需生成几何。每轮重建组首次线框中位数从 40.60 到 39.80 毫秒，首次纹理中位数从 122.31 到 121.27 毫秒，仍可感觉等待。

### 资源代价

超大地图两组测试的 Vulkan 本地堆采样峰值均从 294.26 升到 347.26 MiB，增加 53 MiB。35,881 个固体的连续切换组两版采样峰值均为 151.82 MiB。驱动预算最多每 500 毫秒刷新一次。堆用量包含驱动保留空间，采样可能遗漏瞬时峰值，不等于单个缓冲区大小。

另用新版执行 [160 轮资源重建](../../build_qa/vk-cache-1221/endurance.csv)，每轮都先释放文档资源，重新绘制两种模式后再来回切换。切回线框和纹理的中位耗时为 0.85 和 0.89 毫秒，最大 1.50 和 3.41 毫秒，两次回切上传始终为零。960 帧与旧版相应视点一致。[验证记录](../../build_qa/vk-cache-1221/verify.txt)和[运行日志](../../build_qa/vk-cache-1221/endurance.log)已保存。进程私有提交量按每 20 轮最后的纹理帧取中位数，依次为 940.18、973.21、974.78、975.39、975.40、975.36、975.34、975.35 MiB。初期增加约 35 MiB 后趋稳。Vulkan 本地堆采样峰值 288.51 MiB。这 42 秒的样本不能证明长时间运行没有泄漏。

## 测试条件

基线为[工作区记录](../../build_qa/vk-cache-1221/baseline.txt)中的 56a1d5b，加 75 项未暂存和 49 项未跟踪文件，暂存为空。保留原工作区，先检查 Git 状态和差异。本轮独立目录使用 Windows x64、MSVC 2022、C++20、Qt 6 Widgets、Ninja Release、GoogleTest。日志确认 NVIDIA GeForce RTX 5070 和 Vulkan。合成 MAP，无真实游戏和 BSP 潜在可见集。

模式切换顺序与上轮一致。以 1004 × 647 在全景位置 (-9700,0,3900) 画线框、纹理、阴影，在地面位置 (-5900,0,110) 移动后切回线框，再回到纹理。resize 每轮交替使用 1920 × 1080 和 1004 × 647。图像计时含 Vulkan 绘制和读回，排除校验和采样。reset 在每轮前释放并重建文档资源，不重建设备。其余场景在同一文档连续切换。窗口组由 Qt 直接触发选择器，计时含处理更新请求。每个进程排除一轮预热。两组测试先新后旧、再旧后新。小地图和交替分辨率各一组。中位数取中间两项平均值，P95 取升序第 ⌈0.95 N⌉ 项。

[新增测试修改前的记录](../../build_qa/vk-cache-1221/red.log)显示切换会重复上传。最初选用红色贴图，选中红色高亮时无法分辨，改用蓝色测试材质保留画面差异断言。计时对照两版使用同一份地形测试代码。修改头文件后同时[强制重编引用方](../../build_qa/vk-cache-1221/rebuilt.txt)。[最终专项结果](../../build_qa/vk-cache-1221/check.log)覆盖切换、选中、修改、撤销、材质替换、切图释放、关闭大缓存、流式绘制、F5 和旧渲染设置。

## 复现

使用 VS 2022 x64 开发环境，在新的 build_qa 子目录中配置。脚本和两版二进制一同保留。对照程序 control.exe 在修改应用源码前由 gams_ui_tests.exe 复制而来。复测需保留对照程序，以新的输出目录运行，脚本拒绝覆盖已有样本。

```powershell
$b='build_qa/vk-cache-1221'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams_ui_tests gams
$env:QT_QPA_PLATFORM='windows'
$env:QT_SCALE_FACTOR='1'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
& "$b/gams_ui_tests.exe" '--gtest_filter=VulkanPreview.WireAndTexturedWorldSurviveSwitchesButNotEditsOrDiscard:VulkanPreview.WalkIndicesAlternateWithResidentWireAndSkipTriangleOnlyFrames:VulkanPreview.LargeIndexedWireReusesLinesAndInvalidatesOnEdit:VulkanPreview.DenseSelectionAbove128MiBReusesGeometryAcrossTurns:VulkanPreview.DenseShadedWorldReusesGeometryDuringFastMotion:VulkanPreview.WalkShadingReusesTexturedWorldAndMatchesStreamedPixels:VulkanPreview.AppendingToResidentWorldOnlyUploadsNewFaces:VulkanPreview.TransientBrushMatchesFullSceneAndLeavesNoCachedGeometry:ViewPerformance.VulkanStaticMaterialReplacementRetiresStaleImages:ViewPerformance.VulkanPatchKeepsTextureSlotsAndInvalidatesBothPagesOnUndo:ViewPerformance.VulkanWireReusesStoppedPoseAcrossTurnsAndStyleChanges:ViewPerformance.VulkanParallelOverlapPreservesCutsAcrossWorkerBoundaries:VulkanLifetime.DropPendingTexturesAndUploadEachSurvivingTextureOnce:VulkanLifetime.DiscardDocumentReleasesPendingAndRenderedTextures:VulkanLifetime.PressureEvictsUnusedTexturesBeforeReuploadingVisibleOnes:VulkanToolTransparency.CachedToolFacesFollowViewHiddenGroupsAndSceneEdits:VulkanWalkTools.HiddenWallStillBlocksTheWalkerAndCoplanarMaterialsSurvive:EditorLayoutTest.TexturedWalkReusesWorldAndHonoursCacheSwitch:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
python -B "$b/compare.py" reset repeat large ui resize small
$env:GAMS_REQUIRE_MODE_CACHE='1'
$env:GAMS_VK_LAPS='160'
$env:GAMS_VK_STRESS='reset'
$env:GAMS_VULKAN_SWITCH_CSV="$pwd/$b/endurance.csv"
& "$b/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.VulkanTerrainModeSwitch'
python -B "$b/stats.py"
python -B "$b/verify.py"
```

[配置](../../build_qa/vk-cache-1221/config.log) · [基线构建](../../build_qa/vk-cache-1221/build.log) · [新版构建](../../build_qa/vk-cache-1221/update.log) · [对照脚本](../../build_qa/vk-cache-1221/compare.py) · [统计](../../build_qa/vk-cache-1221/stats.py) · [校验脚本](../../build_qa/vk-cache-1221/verify.py) · [原始样本与同名日志](../../build_qa/vk-cache-1221/)

## 未验证项

结果限本机合成数据，未测真实地图、游戏、32 位设备、其他显卡、真实显存耗尽或显示器实际出图延迟。未运行完整回归，未打包发布，未覆盖正式版。

## 清理与独立运行

按[清单](../../build_qa/vk-cache-1221/cleanup.txt)逐项检查路径、重解析点和大小，删除本轮 450 个编译中间文件、静态库和缓存，合计 559,061,614 字节（533.16 MiB），不含中途强制重编的对象文件。保留[测试版和对照程序](../../build_qa/vk-cache-1221/hashes.txt)、依赖和测量数据。清理后[默认切换与旧渲染设置测试](../../build_qa/vk-cache-1221/standard.log)共 3 项通过，[gams.exe --smoke-test](../../build_qa/vk-cache-1221/smoke.log)退出码 0。未检出 OpenGL 模块，临时目录无残留文件。
