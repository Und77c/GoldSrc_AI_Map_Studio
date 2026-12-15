# Vulkan 远处纹理与叠加绘制复测

2026-12-15，GAMS-P1。基线为 `03bf5ef` 加开始时的工作区改动，77 个已改文件、130 个未跟踪文件（逐个展开），暂存区为空。沿用 `build_qa/assistant-m32-x64` 独立测试构建。Windows x64 Release，MSVC 2022、Qt 6.8.1、Ninja，`GAMS_VIEWPORT_LAB=OFF`。离屏测试和原生窗口都报告 **Vulkan · NVIDIA GeForce RTX 5070**。

## 画面检查

- [纹理过滤测试](../../tests/integration/walk_gpu.cpp)将 64×64 黑白格投到正对镜头的平面上。每个屏幕像素覆盖 4×4 个纹素时，水平移一个纹素，原先开启过滤的中心红通道从 0 跳到 255。改用多级纹理后两次均在 127–128。放大到每个纹素占 4×4 像素时，格子中心仍分别为黑、白。关闭过滤保留原来的最近点结果。带透明孔洞的测试点仍显示背景，深度为零。
- [BrushVulkan](../../apps/desktop/brush_vulkan.cpp) 只为开启过滤的非纯色、不透明颜色纹理生成缩小图。12×6 样例的三个额外层合计 88 字节，纯色和含透明像素的样例均为 0。按纹素计入缓存预算，未测驱动实际分配量。重复绘制不增加上传次数，首帧前释放后待上传数及存活数回到起点。
- 有 CPU 叠加时，直接在颜色读回数据中恢复背景，交给 QImage 持有。黑色表面与空背景可区分，旧图缓冲不再被写入。原来 [rasterizeMap](../../apps/desktop/editor_render.cpp) 每帧重新分配深度数组，现在同一个视口按像素数复用，完整覆盖，回到纯 GPU 绘制时释放。深度读回量未变。
- 原生窗口第一轮 118 项通过，1 项失败。F5 读空槽时，320 像素宽的视口只显示「空…」，260 像素宽时整条消息都被省略。之前的 M31 测试程序也在原有断言处失败。[showNavigation](../../apps/desktop/map_editor.cpp) 在宽度不足时依次省略 Tab 提示和槽号，保留行走模式和操作反馈。[回归](../../tests/integration/editor_layout.cpp) 还检查提示与帧率区域分离。

## 性能实测

沿用[固定房间和中庭的场景、视点及操作](vulkan-readback-2026-12-12.md)，每组各跑三轮。表格取三轮中位数的中位数和三轮 P95 的中位数。P95 表示约 95% 的样本不超过这个时间。计时使用默认关闭的纹理过滤，单独验证叠加绘制优化。F5 提示排版调整在计时后进行，没有参与计时的编辑器视口绘制。

1280×720 合成房间，视点 (0, 0, 60)，偏航和俯仰均为 0。每轮每组预热 30 帧，记录 240 帧。耗时单位为毫秒。

| 离屏绘制 | 中位耗时，前 → 后 | P95，前 → 后 |
| --- | ---: | ---: |
| 流式，无编号 | 0.922 → 0.925 | 1.117 → 1.096 |
| 静态，编号图，无模型 | 0.975 → 0.980 | 1.181 → 1.176 |
| 静态，编号图和可见标记 | 3.754 → 2.839 | 4.142 → 3.106 |

带标记组中位耗时减少约 24.4%。仅改颜色数据处理的中间版本为 3.364 毫秒。该组每帧仍读回 7,372,800 字节，另两组为 3,686,400 字节。各组末帧像素 SHA-256 前后一致，中心编号分别通过 0 和 8 的断言。

320×252 原生窗口，自动取景，关闭限帧和动画纹理。每轮预热 30 次后测 720 次重绘间隔，再在水平中线 1/2 和 1/4 宽处交替点击 100 次。点选只测同步鼠标处理，未包含随后的重绘。耗时单位为微秒。

| 场景 | 重绘中位数 | 重绘 P95 | 点选中位数 | 点选 P95 |
| --- | ---: | ---: | ---: | ---: |
| 房间 | 324.60 → 324.85 | 502.3 → 498.9 | 248.75 → 248.95 | 382.1 → 366.8 |
| 中庭 | 339.60 → 339.60 | 521.4 → 508.7 | 256.90 → 256.80 | 397.5 → 400.4 |

两组重绘和点选中位数基本持平。每个场景前后共 6 张 PNG 的 SHA-256 完全一致，交替点选均为实体 0。另有模型与遮挡测试验证非零编号。

## 复测

最终 `desktop_start` 和 `desktop_workflow` 均通过。119 项定向 GoogleTest 通过，无失败或跳过。默认关闭的离屏计时用例另跑三轮。构建时 Qt 部署工具提示缺少 `.deps/translations/catalogs.json`，未核验 Qt 自带翻译。未改动翻译资源。

在已配置好 Qt、MSVC 2022 和 Ninja 的仓库根目录运行。测试只使用合成数据，日志和截图保存在本机 `build_qa/vk-display-1215`。

```powershell
$b = "$PWD/build_qa/assistant-m32-x64"
$log = "$PWD/build_qa/vk-display-1215"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
cmake --build $b -j 8 --target gams_ui_tests gams
& "$b/gams_ui_tests.exe" --gtest_filter=VulkanReadback.DISABLED_FixedRoomTiming --gtest_also_run_disabled_tests --gtest_repeat=3
if (!(Test-Path "$log/relay_atrium_scripted.map")) {
    New-Item -ItemType Directory -Force -Path $log
    python -I tests/fixtures/ai/relay_atrium.py $log --entity-script
}
foreach ($scene in @("$PWD/tests/fixtures/room/room.map", "$log/relay_atrium_scripted.map")) {
    $env:GAMS_SYNTHETIC_VIEW_BENCHMARK = $scene
    foreach ($n in 1..3) {
        $env:GAMS_VIEW_BENCHMARK_IMAGE = "$log/check-$([IO.Path]::GetFileNameWithoutExtension($scene))-$n.png"
        & "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark
    }
}
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$PWD/tests/fixtures/room/room.map"
$env:GAMS_VIEW_BENCHMARK_IMAGE = "$log/check-ctest.png"
$env:GTEST_FILTER = 'VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorWalkControls.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.FixedCameraViewportBenchmark:EditorLayoutTest.Walk*:EditorLayoutTest.FourViewsSplit*:EditorLayoutTest.TexturedCamera*:EditorLayoutTest.ClickingVisibleModel*:EditorLayoutTest.SelectedLightShows*:EditorLayoutTest.PurplePoint*:EditorLayoutTest.TeleportDestination*:EditorLayoutTest.EnvSpriteRenders*:*.SixLocalSkyFaces*:*.SkyOpacityAndMixed*:*.UncompiledRoomHas*:SurfaceProperties.SelectedFaceBlends*:EditorLayoutTest.MapModelsProject*'
ctest --test-dir $b -R '^(desktop_workflow|desktop_start)$' --output-on-failure
```

**未验证**　未测实际地图、其他显卡、开启过滤后的大批量贴图首次上传耗时、持续显存占用或显示器端到端延迟。未据离屏耗时估算游戏帧率，未运行游戏、HLDS 或打包流程。
