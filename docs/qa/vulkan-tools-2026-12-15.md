# 特殊纹理半透明的 Vulkan 复测

2026-12-15，GAMS-P1。基线为 `03bf5ef` 加已有的 78 个已改文件、131 个未跟踪文件，暂存区为空。保留上轮修改。Windows x64 Release，Qt 6.8.1、MSVC 2022、Ninja，`GAMS_VIEWPORT_LAB=OFF`，Vulkan · NVIDIA GeForce RTX 5070。测试只使用合成数据。

## 720p 离屏实测

在 `renderMapGpu` 中使用静态缓存，纹理模式，视点 (0, 0, 0)，偏航和俯仰为 0。绿色墙面在 X=100，红色 CLIP 在 X=32，三层时再加 X=40、48。每层覆盖全屏，贴图均为 64×64 纯色。每组预热 6 帧，测 30 帧，重复 3 轮。下表分别取三轮中位数的中位数和三轮 P95 的中位数，单位为毫秒。

| CLIP 层数 | 半透明 | 过滤 | 中位数，前 → 后 | P95，前 → 后 |
| ---: | --- | --- | ---: | ---: |
| 1 | 关 | 关 | 0.813 → 0.859 | 1.002 → 0.980 |
| 1 | 开 | 关 | 7.525 → 0.878 | 8.444 → 1.039 |
| 1 | 关 | 开 | 0.930 → 0.867 | 1.128 → 1.052 |
| 1 | 开 | 开 | 23.972 → 0.882 | 27.084 → 1.042 |
| 3 | 关 | 关 | 0.799 → 0.868 | 0.962 → 0.995 |
| 3 | 开 | 关 | 18.518 → 0.931 | 19.804 → 1.088 |
| 3 | 关 | 开 | 0.872 → 0.887 | 1.034 → 1.064 |
| 3 | 开 | 开 | 67.181 → 0.935 | 73.050 → 1.077 |

开启半透明时，QRhi 每帧向 CPU 返回的数据从 7,372,800 降至 3,686,400 字节。测试点 (641, 362) 的颜色前后一致，一层为 `#807f00`，三层为 `#df1f00`。关掉半透明时有几组中位数略高，未确认不透明绘制有稳定收益。

## 原生窗口实测

从合成房间副本移除点实体，将 GRID 改为 CLIP。用 `EditorLayoutTest.FixedCameraViewportBenchmark` 的本机测试副本固定 640×360，自动取景，启用特殊纹理透明和纹理过滤，关闭限帧和动画纹理。为单独比较 CPU 合成和 Vulkan 合成，旧组链接改动前的 `editor_render.cpp`，两组使用相同的最终版 Vulkan 后端。交替运行 3 轮，分别预热 30 次、重绘 720 次，在中线二分之一和四分之一宽处交替点击 100 次。

| 指标 | 中位数，前 → 后 | P95，前 → 后 |
| --- | ---: | ---: |
| 重绘间隔 | 4.508 → 0.684 ms | 6.436 → 0.908 ms |
| 同步点选处理 | 442.8 → 416.1 µs | 683.1 → 672.1 µs |

点选结果始终为 0 和 −1，点选计时不含后续重绘。重绘间隔中位数缩短约 85%。每组内部三张截图一致。跨组比较，230,400 个像素中有 3 个边缘像素不同，位置为 (162, 133)、(477, 133)、(335, 313)。未断言轮廓逐像素完全相同。

## 回归与复测

最终 `desktop_start` 和 `desktop_workflow` 都通过。定向运行 122 项 GoogleTest，无失败或跳过。默认关闭的普通房间计时用例未计入。窗口报告的实际设备为 Vulkan · NVIDIA GeForce RTX 5070。

原测试中 96×64 的双层面画面需要 24,576 字节，旧路径还传回同样大小的深度图。新增断言先失败，改动后通过。原有双层颜色和点选断言保留。新增测试还覆盖透明孔洞、前后遮挡、选中标记、静态缓存、过滤开关、缩放、不同透明度以及夹在两层之间的精灵。精灵混合用例逐像素比较颜色和编号图。

在配置好的 VS 2022 x64 环境中从项目根目录运行。计时探针、截图和原始日志在本机 `build_qa/vk-display-1215/tool-overlay`，离屏探针为 `probe.cpp`，原生窗口为 `native.cpp`，原始数据为 `run.log`、`final.log`、`old-*.log` 和 `new-*.log`。

```powershell
$b = "$PWD/build_qa/assistant-m32-x64"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$PWD/tests/fixtures/room/room.map"
$env:GTEST_FILTER = 'VulkanToolTransparency.*:VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorWalkControls.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.FixedCameraViewportBenchmark:EditorLayoutTest.Walk*:EditorLayoutTest.FourViewsSplit*:EditorLayoutTest.TexturedCamera*:EditorLayoutTest.ClickingVisibleModel*:EditorLayoutTest.SelectedLightShows*:EditorLayoutTest.PurplePoint*:EditorLayoutTest.TeleportDestination*:EditorLayoutTest.EnvSpriteRenders*:*.SixLocalSkyFaces*:*.SkyOpacityAndMixed*:*.UncompiledRoomHas*:SurfaceProperties.SelectedFaceBlends*:EditorLayoutTest.MapModelsProject*'
ctest --test-dir $b -R '^(desktop_workflow|desktop_start)$' --output-on-failure
```

**限制**　光照预览、面编辑、需要 CPU 绘制的天空等仍沿用原合成路径。夹有可见精灵或半透明点实体时，CPU 仍要处理它和排在它之后的图层。大量重叠面会增加显卡上的复制和绘制次数。未测真实地图、其他显卡或持续显存占用。没有从离屏耗时推算实际显示帧率。F5 原本关闭此选项，未改变该行为。
