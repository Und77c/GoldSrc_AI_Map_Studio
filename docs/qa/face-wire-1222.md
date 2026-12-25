# 纹理应用模式下的线框与实色大选区

2026-12-22。基线为 `3c8c9b9` 加已有的 28 个修改和 57 个未跟踪项，无暂存差异。保留工作区内的实体图等改动。只构建 [Windows x64 测试版（已清理）](refine-1224.md#archive-face-wire-1222)，没有替换原程序、打包或发布。没有打开真实地图、运行游戏或编译 BSP。

## 复现与修改

录像 QQ20261222-17451.mp4 约第 7 秒实色视图显示 9,633 次叠加绘制。第 16 秒线框显示软件绘制，CPU 渲染 1,052.05 毫秒，表面面板显示 78,936 个面。未找到此次导出的逐帧文件。此处是 MAP 编辑视图，不使用 [BSP 的 PVS](hint-vis.md)。

先补 GoogleTest。[原实现](../../build_qa/face-wire-1222/before.log)的两个新测试失败，面工具即使选区为空也拒绝 Vulkan 线框，320 个重叠 HINT 固体需要 320 次叠加绘制。

- [视口](../../apps/desktop/editor_render.cpp)允许面工具使用原有 Vulkan 线框。遮罩用[独立的一批三角形](../../apps/desktop/walk_gpu.cpp)覆盖正反两面，随后绘制常驻线条、模型与标记。切换遮罩无需重传线框网格。连线仍使用独立的遮挡检测。几何拖动、编辑中的表面预览、光照和设备异常仍保留原处理。
- [Vulkan 管线](../../apps/desktop/brush_vulkan.cpp)对实色面工具中至少 256 个叠加项启用独立颜色混合。保持原排序，只合并顶点连续且材质相同的批次。[片元着色器](../../apps/desktop/brush_vulkan.frag)分别写入颜色、编号和深度。不支持独立混合或管线创建失败时，沿用逐层拷贝。透明叠加的舍入与原整除算法可能不同，单层样点各通道误差实测不超过 1，多层未作逐像素等价保证。
- [第一版](../../build_qa/face-wire-1222/trial.log)的线框和实色中位耗时分别为 37.78 和 37.17 毫秒。[分阶段记录](../../build_qa/face-wire-1222/profile.log)表明实色读回后仍有大量标记工作。最终按组准备线框遮罩和标记。实色至少 1,024 个标记候选时，在只读深度上并行判断，按面序写回像素。线框的角点和箭头按批次画在边线上方，重叠位置可能与原逐面绘制不同。

## 专项实测

Ryzen 5 5600X，RTX 5070，Vulkan 1.2，MSVC 19.44，Qt 6.8.1，GoogleTest 1.15.2，Ninja Release，详细记录功能已编入。使用[固定合成路线](../../tests/integration/walk_gpu.cpp)，13,089 个盒子共 78,534 个选面，约三分之二使用 HINT。671 × 368，开启大缓存、透明工具纹理和空间裁剪。同样的相机转动，预热 3 帧再测 20 帧，中心点取样。表中为毫秒，中位数取中间两项平均值，P95 取第 19 项。

| 模式 | 同步渲染中位数 前 → 后 | 渲染 P95 前 → 后 | 点选中位数 前 → 后 | 点选 P95 前 → 后 |
|---|---:|---:|---:|---:|
| 线框 | 189.52 → 16.18 | 198.01 → 18.58 | 0.172 → 0.167 | 0.213 → 0.189 |
| 实色 | 80.03 → 21.17 | 84.05 → 24.05 | 0.171 → 0.166 | 0.181 → 0.189 |

[最终单测](../../build_qa/face-wire-1222/after.log)确认两种视图均为 Vulkan。线框每帧提交 112,428 至 117,612 条线段。实色叠加绘制从每帧 9,516 至 11,241 次降到 1 次，这组数据只有同材质的连续叠加面。40 次点选的固体编号均与基线一致，实色点选 P95 略有增加，不宣称点选加速。同步渲染含读回，点选只测 pickMapSurface，未测显示器帧间隔或实际点击到显示延迟。

[专项复测](../../build_qa/face-wire-1222/final-checks.log)共 16/16 通过，含线框和实色中位数 15.83 和 23.00 毫秒的第二轮测量。[统计明细](../../build_qa/face-wire-1222/timing.log)依次为模式、日志名、样本数、渲染中位数与 P95、点选中位数与 P95、叠加绘制和线段各自的最小及最大数量。新测试检查遮罩切换、UV 箭头、遮挡、编号和深度、串行与并行标记一致性。原界面测试中面工具的预期从零条线调整为继续绘制，切换纹理后仍要求零条线。窗口实测 F3 继续采样，旧 OpenGL 设置仍用 Vulkan，测试目录没有 OpenGL 模块。未运行全量回归，未测其他显卡、x86 或用户地图，不估算实图 FPS。

## 复现

在 VS 2022 x64 开发者 PowerShell 中从项目根执行，使用新目录。原始[配置日志](../../build_qa/face-wire-1222/config.log)和[最终构建日志](../../build_qa/face-wire-1222/final-build.log)已保留。

```powershell
$b='build_qa/face-wire-1222-repeat'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_SCALE_FACTOR='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON -DGAMS_QA_TRACE=ON
cmake --build $b -j 8 --target gams gams_ui_tests
Copy-Item -LiteralPath .deps/bin/Qt6Test.dll -Destination $b
& "$b/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanFaceSelection.WirePaint*:VulkanFaceSelection.DenseFlat*:VulkanFaceSelection.DISABLED_DensePaintRoute"
& "$b/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanFaceSelection.Wire*:VulkanFaceSelection.Dense*:VulkanFaceSelection.Mask*:VulkanFaceSelection.Selected*:VulkanFaceSelection.DISABLED_DensePaintRoute:VulkanPreview.WireLinksMatchOcclusionAndReuseGeometry:VulkanPreview.StaticWireOcclusionKeepsVisibleLinksAcrossFrames:VulkanPreview.AnimatedWireLinkDepthKeepsStaticWalls:VulkanPreview.LargeIndexedWireReusesLinesAndInvalidatesOnEdit:VulkanToolTransparency.KeepsBackgroundHolesDepthAndPointIdsWhenSwitchingViews:VulkanToolTransparency.DisjointFacesWithMixedOpacityKeepPointOrderAndSelection:VulkanMixedOverlap.TransparentMarkersKeepIdsAndSelectionWithoutCpuDepth:EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:BrushSelection.MarqueeToTextureApplicationSelectsAndEditsEveryFace"
Start-Process -FilePath "$pwd/$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -PassThru -Wait
```

## 清理与交付

按[本轮清单](../../build_qa/face-wire-1222/cleanup.csv)逐个核验并删除 477 个编译中间文件、缓存和重复的构建输出，按已删除文件长度合计 614,209,255 字节。复查清单剩余 0 项。保留可运行程序、测试工具、运行依赖和日志。清理后不加开发环境路径，执行[独立启动检查](../../build_qa/face-wire-1222/smoke.log)，退出码 0。测试版勾选 F3「详细记录（测试版）」再开始记录，会在程序旁的 `qa-traces` 保存本机日志。
