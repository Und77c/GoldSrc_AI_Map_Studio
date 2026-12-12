# Vulkan 视口显示优化复测

2026-12-12，GAMS-P1。基线为 `79bc469` 加本轮开始时的工作区，含 70 个已修改文件和 6 个未跟踪文件，暂存区为空。沿用 [P1 复审](p1-review-2026-12-12.md) 的独立构建目录，重新测量优化前数据。仅使用本地合成场景。

## 发现与处理

1. **每帧多传一至两张图，影响重绘。** `editor_render.cpp::rasterizeMap` 总会准备深度数组，`brush_vulkan.cpp::BrushVulkan::render` 会读回整张深度图。请求点选时即使没有 GPU 模型也会取回编号图。先加 GoogleTest，211×133 的不透明画面只需要 112,252 字节，实际取回 224,504 字节。加一个 CPU 标记并请求编号时只需 224,504 字节，实际取回 336,756 字节。
2. **只取颜色时仍逐像素复制。** 原实现把透明黑色清屏值替换为背景色。现在仅取颜色时，先用最终背景色清屏，让 `QImage` 持有 QRhi 返回的像素，省去这次复制。其余路径保留零值清屏，避免空白处变成有效的深度或编号。

GPU 仍执行深度测试。只要 CPU 需要合成玻璃、部分天空、选中面、精灵、可见标记或目标连线，就保留深度读回。判断普通标记是否出界时复用绘制条件，模型与精灵不能仅按原点裁掉。没有 GPU 模型绘制时先清零所请求的编号图，避免复用上一帧的点选结果。

## 实测

Windows x64 Release，MSVC 2022、Qt 6.8.1、CMake 与 Ninja，`GAMS_VIEWPORT_LAB=OFF`。测试输出确认设备为 **Vulkan · NVIDIA GeForce RTX 5070**。各阶段在同一设备、视点和操作序列下重复 3 轮。表中分别取三轮中位数的中位数、三轮 P95 的中位数。P95 表示约 95% 的样本不超过该耗时。

### 1280×720 离屏绘制

`tests/fixtures/room/room.map`，平涂，视点 (0, 0, 60)，偏航和俯仰均为 0。清除原有标记，最后一组单独加入 (60, 0, 60) 标记。每轮每组预热 30 帧，计时 240 次 `renderMapGpu`。中间阶段只减少读回，最终阶段再省去纯颜色复制。

| 模式 | 每帧读回字节，前 → 后 | 中位耗时 ms，前 → 中间 → 后 | P95 ms，前 → 后 |
| --- | ---: | ---: | ---: |
| 不透明，流式，无点选图 | 7,372,800 → 3,686,400 | 3.294 → 1.652 → 0.907 | 4.103 → 1.206 |
| 静态缓存，需要点选图，无模型 | 11,059,200 → 3,686,400 | 4.642 → 1.729 → 1.060 | 5.357 → 1.242 |
| 静态缓存，点选图与可见 CPU 标记 | 11,059,200 → 7,372,800 | 5.216 → 3.916 → 4.073 | 6.605 → 4.675 |

读回字节是 `WalkGpu::lastReadbackBytes()` 统计的 QRhi 返回数据大小。带标记组仍需要深度，第二步不会省去该组的复制，最终中位耗时比中间阶段略高。三组各 9 个末帧的原始像素 SHA-256 在组内完全一致。后两组中心像素编号分别为 0 和 8。

### 483×252 原生窗口

每个场景每轮重新启动测试，自动取景，关闭帧率限制和纹理动画。预热 30 次后记录 720 次窗口重绘间隔，包含事件处理。再在水平居中线的二分之一和四分之一宽度处交替点选 100 次，单独计时同步鼠标处理，不含后续重绘。

| 场景 | 重绘中位数 µs | 重绘 P95 µs | 点选中位数 µs | 点选 P95 µs |
| --- | ---: | ---: | ---: | ---: |
| 合成房间 | 430.45 → 382.00 | 601.9 → 567.9 | 17.80 → 17.80 | 24.6 → 24.3 |
| 合成中庭 | 442.90 → 405.65 | 607.3 → 576.0 | 272.10 → 276.55 | 403.2 → 404.2 |

重绘中位间隔分别缩短约 11.3% 和 8.4%。中庭点选中位耗时增加 4.45 µs，三轮范围从 263.80–272.35 µs 变为 265.80–284.10 µs，区间重叠，未确认稳定变化。每个场景 9 张 PNG 的 SHA-256 完全一致。两处点选始终返回实体 0，非零编号另用标记和模型测试验证。

## 验收与复测

主程序和 UI 测试编译通过。`desktop_start` 与 `desktop_workflow` 均通过，后者定向运行 103 项 GoogleTest，0 失败、0 跳过。读回与纹理寿命共 3 项另跑 20 轮，60 次全部通过。覆盖首帧前释放、上传计数、标记遮挡、模型编号、透明合成、窗口尺寸变化、渲染器销毁后保留旧帧以及修改图像副本。计时用例单独启用。工作区与暂存区差异检查通过。

在仓库根目录的 VS 2022 x64 开发者 PowerShell 中，按 P1 复审报告配置好 Release 构建后运行。中庭由本地脚本生成，无外部服务调用。

```powershell
$b = "$PWD/build_qa/review1212"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
cmake --build $b -j 7 --target gams_ui_tests gams
& "$b/gams_ui_tests.exe" --gtest_filter=VulkanReadback.* --gtest_also_run_disabled_tests --gtest_repeat=3
& "$b/gams_ui_tests.exe" --gtest_filter=VulkanReadback.*:VulkanLifetime.* --gtest_repeat=20
if (!(Test-Path "$b/relay/relay_atrium_scripted.map")) {
    New-Item -ItemType Directory -Force -Path "$b/relay"
    python -I tests/fixtures/ai/relay_atrium.py "$b/relay" --entity-script
}
foreach ($scene in @("$PWD/tests/fixtures/room/room.map", "$b/relay/relay_atrium_scripted.map")) {
    $env:GAMS_SYNTHETIC_VIEW_BENCHMARK = $scene
    foreach ($run in 1..3) {
        $env:GAMS_VIEW_BENCHMARK_IMAGE = "$b/check-$([IO.Path]::GetFileNameWithoutExtension($scene))-$run.png"
        & "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark
    }
}
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$PWD/tests/fixtures/room/room.map"
$env:GAMS_VIEW_BENCHMARK_IMAGE = "$b/check-ctest.png"
$env:GTEST_FILTER = 'VulkanReadback.*:VulkanLifetime.*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorWalkControls.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.FixedCameraViewportBenchmark:EditorLayoutTest.Walk*:EditorLayoutTest.FourViewsSplit*:EditorLayoutTest.TexturedCamera*:EditorLayoutTest.ClickingVisibleModel*:EditorLayoutTest.SelectedLightShows*:EditorLayoutTest.PurplePoint*:EditorLayoutTest.TeleportDestination*:EditorLayoutTest.EnvSpriteRenders*:*.SixLocalSkyFaces*:*.SkyOpacityAndMixed*:*.UncompiledRoomHas*:SurfaceProperties.SelectedFaceBlends*'
ctest --test-dir $b -R '^(desktop_workflow|desktop_start)$' --output-on-failure
```

本机日志在构建目录中，`vk-before-*`、`vk-fast-*`、`vk-direct-*` 分别记录三个阶段。基线计时日志中新增的读回字节断言按预期失败。最终以 `vk-direct-ui.log` 和 `vk-repeat.log` 核对回归结果。

**估算与未验证范围**　未从离屏耗时估算显示器帧率，也未从读回字节推算显存或总线流量。未测真实地图、完整 F5 路线的呈现延迟、其他显卡或长时间显存变化。本轮限于视口相关回归，未重跑无关模块。
