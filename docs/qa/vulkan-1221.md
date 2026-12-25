# Vulkan 纹理切换专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-vulkan-1221) · [23 项功能验证](../../build_qa/vulkan-1221/final.log) · [逐帧对照](../../build_qa/vulkan-1221/verified.txt)

## 测量条件

[基线](../../build_qa/vulkan-1221/baseline.txt)为 56a1d5b 加 75 项未暂存修改、47 项未跟踪文件，暂存为空。保留现有工作区，检查状态和差异后在独立目录构建。Windows x64，MSVC 2022，C++20，Qt 6 Widgets，GoogleTest，Ninja Release。设备日志确认 NVIDIA GeForce RTX 5070 使用 Vulkan。两组测试均生成 35,881 个固体的合成地形和出生点。表中以毫秒计时，中位数取中间一项或两项平均值，P95 取升序第 ⌈0.95 N⌉ 项。

## 固定视点实测

`ViewPerformance.VulkanTerrainModeSwitch` 直接调用 renderMapGpu，渲染 1004 × 647 图像并读回。每版独立启动 3 次，每次预热 1 轮，正式测 8 轮。每轮调用 discardDocument 释放文档几何和材质，保留设备。用 32 × 32 渐变纹理，先在 (-9700,0,3900) 看全景，再到 (-5900,0,110) 看地面。图像校验在计时结束后执行。[统计](../../build_qa/vulkan-1221/render-summary.csv)每个动作前后各 24 次。

| 动作 | 前中位数 | 后中位数 | 前 P95 | 后 P95 |
| --- | --- | --- | --- | --- |
| 首次画线框 | 42.01 | 42.20 | 47.15 | 45.23 |
| 首次切到纹理 | 194.12 | 126.52 | 208.06 | 133.33 |
| 纹理转阴影 | 0.98 | 0.95 | 1.09 | 1.39 |
| 移动视角 | 0.87 | 0.85 | 0.97 | 0.96 |
| 切回线框 | 44.71 | 45.09 | 46.29 | 48.90 |
| 再切回纹理 | 96.17 | 91.11 | 100.57 | 96.77 |

首次和再次切换纹理中位时间分别缩短 34.8% 和 5.3%。切回线框中位数增加 0.38 毫秒，P95 增加 2.61 毫秒。纹理转阴影 P95 增加 0.30 毫秒。这几项未证明提速。逐一核对 144 对正式样本，SHA-256 及上传字节数完全一致。首次纹理仍上传 76,164,480 字节，纹理转阴影和移动均为 0 字节。

原始记录见[before1](../../build_qa/vulkan-1221/before1.csv)（[日志](../../build_qa/vulkan-1221/before1.log)）、[before2](../../build_qa/vulkan-1221/before2.csv)（[日志](../../build_qa/vulkan-1221/before2.log)）、[before3](../../build_qa/vulkan-1221/before3.csv)（[日志](../../build_qa/vulkan-1221/before3.log)）、[after1](../../build_qa/vulkan-1221/after1.csv)（[日志](../../build_qa/vulkan-1221/after1.log)）、[after2](../../build_qa/vulkan-1221/after2.csv)（[日志](../../build_qa/vulkan-1221/after2.log)）、[after3](../../build_qa/vulkan-1221/after3.csv)（[日志](../../build_qa/vulkan-1221/after3.log)）。

## 编辑器窗口实测

用 ViewPerformance.TerrainMotion 在 Windows 上交替启动上轮 [walk-fast 测试版](walk-fast-1221.md)和新版，各 3 次，启用 Vulkan 直接呈现。线框视口 500 × 322，F5 视口 1004 × 647。取 r12frame 日志中上传 76,164,480 字节的纹理首帧，用 MapViewport 的绘制计时，未计入此前的事件排队。三轮由 201.071、201.094、201.332 变为 133.272、138.672、133.737，中位数缩短 33.5%。[窗口统计](../../build_qa/vulkan-1221/ui-summary.csv)中的点选计时只覆盖 QTest 鼠标调用，F5 进入包含按键及处理已排队的更新请求，其余移动项测量绘制开始间隔。

| 动作 | 前后样本数 | 前中位数 | 后中位数 | 前 P95 | 后 P95 |
| --- | --- | --- | --- | --- | --- |
| 纹理首帧绘制 | 3 / 3 | 201.09 | 133.74 | 201.33 | 138.67 |
| 线框点选 | 144 / 144 | 1.11 | 1.06 | 1.44 | 1.43 |
| 线框旋转 | 1482 / 1482 | 8.02 | 8.03 | 9.16 | 9.28 |
| 进入 F5 | 3 / 3 | 36.85 | 36.17 | 37.58 | 36.24 |
| 行走 | 1200 / 1199 | 10.01 | 10.01 | 10.94 | 10.97 |
| 飞行 | 1199 / 1198 | 10.01 | 10.01 | 10.93 | 10.92 |

进入 F5 的几何上传仍为 0。新版行走和飞行最长绘制间隔分别为 11.28 和 11.19 毫秒，未记录重复位置。

原始记录见[ui-before1](../../build_qa/vulkan-1221/ui-before1.csv)（[日志](../../build_qa/vulkan-1221/ui-before1.log)）、[ui-before2](../../build_qa/vulkan-1221/ui-before2.csv)（[日志](../../build_qa/vulkan-1221/ui-before2.log)）、[ui-before3](../../build_qa/vulkan-1221/ui-before3.csv)（[日志](../../build_qa/vulkan-1221/ui-before3.log)）、[ui-after1](../../build_qa/vulkan-1221/ui-after1.csv)（[日志](../../build_qa/vulkan-1221/ui-after1.log)）、[ui-after2](../../build_qa/vulkan-1221/ui-after2.csv)（[日志](../../build_qa/vulkan-1221/ui-after2.log)）、[ui-after3](../../build_qa/vulkan-1221/ui-after3.csv)（[日志](../../build_qa/vulkan-1221/ui-after3.log)）。

## 实现和测试

- CoplanarFaces 仅在确认裁切后复制面。Vulkan 完整重算且至少 4,096 个固体时，使用现有绘制线程池并行查找共面遮挡，最多 8 段。每段只读取原始场景和空间索引，在调用线程按原顺序合并，跨分段的相同墙体继续继承前一项裁切。小场景和局部更新串行处理。
- [仅优化遮挡时的试跑](../../build_qa/vulkan-1221/parallel.csv)中首次切换中位约 130 毫秒，再次约 96 毫秒。随后为 Vulkan 静态选区索引预留容量，三角扇沿用已算好的公共顶点，减少重复换算 UV，保持三角形顺序和布局。试跑不参与正式统计。
- 新增跨分段重叠测试，比较串行与并行的裁切顶点和纹理，循环切换不透明和带孔材质。专项还检查了增量移动、斜面、工具贴图、选区、撤销、文档释放、首次绘制前释放纹理和旧 OpenGL 设置下的 Vulkan 视口及 F5。测试目录未发现 OpenGL 模块。

## 复现

在 VS 2022 x64 开发环境执行。[配置](../../build_qa/vulkan-1221/config.log)、[基线构建](../../build_qa/vulkan-1221/base-build.log)、[并行处理构建](../../build_qa/vulkan-1221/parallel-build.log)、[最终构建](../../build_qa/vulkan-1221/vertex-build.log)。基线仅加模式切换测试。修改头文件后，对未修改源文件的两个直接引用方[强制重编](../../build_qa/vulkan-1221/rebuilt.txt)。另两个引用方随源文件修改重编。

```powershell
$b='build_qa/vulkan-1221'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams_ui_tests gams
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_SCALE_FACTOR='1'
$exe="$pwd/$b/gams_ui_tests.exe"
& $exe '--gtest_filter=ViewPerformance.VulkanParallelOverlapPreservesCutsAcrossWorkerBoundaries:ViewPerformance.VulkanMovingSolidsRetainDistantOverlapCuts:VulkanCoplanar.StablePartialOverlapAfterTurnsHidingAndEdits:VulkanCoplanar.SlopedFacesPreserveExposedTextureAndRealDepthGaps:VulkanToolTransparency.CoplanarTrimKeepsEdgesHolesAndHiddenGroups:VulkanToolTransparency.CoplanarToolsKeepSourceOrderAcrossYaw:VulkanWalkTools.HiddenWallStillBlocksTheWalkerAndCoplanarMaterialsSurvive:VulkanPreview.WalkShadingReusesTexturedWorldAndMatchesStreamedPixels:VulkanPreview.DenseShadedWorldReusesGeometryDuringFastMotion:VulkanPreview.LargeIndexedWireReusesLinesAndInvalidatesOnEdit:VulkanLifetime.DropPendingTexturesAndUploadEachSurvivingTextureOnce:VulkanLifetime.DiscardDocumentReleasesPendingAndRenderedTextures:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.TexturedWalkReusesWorldAndHonoursCacheSwitch:VulkanPreview.WalkFansShareVerticesAcrossTrianglesAndResetBetweenFrames:VulkanPreview.WalkIndicesAlternateWithResidentWireAndSkipTriangleOnlyFrames:VulkanPreview.AppendingToLargeWorldPreservesSelectionAndCulling:VulkanPreview.AppendingToResidentWorldOnlyUploadsNewFaces:VulkanWalls.MoreThanEightTexturesKeepOrderAndSurviveReuseAndFilteringChanges:VulkanFaceSelection.MaskUsesWorldTrianglesAndKeepsDepthTestedGuides:VulkanPreview.TransientBrushMatchesFullSceneAndLeavesNoCachedGeometry:ViewPerformance.VulkanPatchKeepsTextureSlotsAndInvalidatesBothPagesOnUndo'
$id=[guid]::NewGuid().ToString()
foreach ($n in 1..3) {
    $env:GAMS_VULKAN_SWITCH_CSV="$pwd/$b/$id-$n.csv"
    & $exe '--gtest_filter=ViewPerformance.VulkanTerrainModeSwitch' *> "$b/$id-$n.log"
}
$env:GAMS_VIEW_TRACE='1'
$env:GAMS_PRESENT_TRACE='1'
$env:GAMS_BENCH_DIRECT='1'
foreach ($n in 1..3) {
    foreach ($version in 'walk-fast-1221','vulkan-1221') {
        $env:GAMS_TERRAIN_CSV="$pwd/$b/$id-ui-$version-$n.csv"
        & "build_qa/$version/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.TerrainMotion' *> "$b/$id-ui-$version-$n.log"
    }
}
```

## 估算与未验证

未推算其他机器的收益。纹理切换仍有百毫秒级等待。绘制计时未覆盖显示器实际出图，帧间隔也不等于硬件输入延迟。未测试真实地图、游戏、x86、其他显卡或完整回归。未打包、发布或覆盖主程序。

## 清理与复核

按[删除清单](../../build_qa/vulkan-1221/cleanup.txt)逐个核实路径、重解析点及大小，清理本次独立目录内 452 个中间文件、静态库和缓存，实际删除文件合计 559,330,521 字节（533.42 MiB），不含中途重编的两个对象文件。保留测试版、Qt 依赖、测试工具和测量记录。清理后[独立执行 3 项测试](../../build_qa/vulkan-1221/post-clean.log)通过，[gams.exe --smoke-test](../../build_qa/vulkan-1221/smoke.log)退出码 0，临时目录剩余 0 个文件。
