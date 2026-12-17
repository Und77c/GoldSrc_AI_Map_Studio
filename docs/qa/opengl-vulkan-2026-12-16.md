# OpenGL 与 Vulkan 同图实测

2026-12-16，在 NVIDIA GeForce RTX 5070 上，优化后的 OpenGL 转头重绘从每秒 174.9 帧提高到 443.5 帧，Vulkan 为 356.7 帧。点选处理时间从 10.60 毫秒降至 1.33 毫秒，Vulkan 为 1.23 毫秒。此处的优化前版本是主程序刚接入离屏 OpenGL 的测试版。

## 测量结果

各列取三次独立进程测量的中位数。帧间隔和点选耗时按「中位数 / P95」列出，单位为毫秒。P95 表示 95% 的样本不超过这个值。

| 渲染方式 | 固定视角 FPS | 固定帧间隔 | 转头 FPS | 转头帧间隔 | 点选处理 |
|---|---:|---:|---:|---:|---:|
| OpenGL 优化前 | 166.3 | 5.95 / 6.67 | 174.9 | 5.72 / 6.11 | 10.60 / 11.15 |
| OpenGL 优化后 | 391.9 | 2.53 / 2.84 | 443.5 | 2.21 / 2.59 | 1.33 / 1.56 |
| Vulkan | 296.0 | 3.35 / 3.73 | 356.7 | 2.69 / 3.21 | 1.23 / 1.50 |

每轮预热 30 帧，固定视角重绘 720 次，右键转头往返 240 步，恢复同一视角后交替点击 100 次。固定重绘包含 Qt 事件处理和静止点选图，转头只计发送移动事件和同步重绘。FPS 为次数除以该段总时间。显示器刷新、手动操作和系统合成会影响观感。点选只计鼠标事件同步处理，不含下一帧高亮。九轮均交替选中世界固体（实体 0）和风扇（实体 90）。

## 画面

同机位截图每组连续三轮的 PNG 哈希一致。开启纹理过滤后，远处条纹与砖墙的杂色减少。对 960 × 540 截图逐像素比较 RGB，优化前 OpenGL 与 Vulkan 的每通道平均绝对误差为 4.87004，优化后为 0.01039（满量程 255）。优化后仍有 10,906 个像素至少一个通道不同，其中 4 个像素差值超过 8，最大差值 97。不能据此推断所有角度逐像素相同。

独立黑白格测试中，优化前远处采样平移一个纹素从 0 跳到 255。优化后两次都在 127.5 ± 1 内。近处细节、透明孔洞、关闭过滤和同深度绘制顺序由 GoogleTest 检查。

本机可打开[截图对比页](../../build_qa/renderer-choice-x64/compare.html)和[九轮数据](../../build_qa/renderer-choice-x64/measurements.csv)。CSV 中 fixed、turn 是 FPS，M 和 P 分别表示中位数和 P95，耗时列单位为微秒。name 对应测试目录里的同名日志和截图。

## 复测

Windows x64，MSVC 2022，Qt 6.8.1，Release，`GAMS_VIEWPORT_LAB=OFF`。用[合成压力地图](../../build_qa/view-api-rich-1210/scene/grid-rich.map)，SHA-256 为 `895cabd8d4a1d85fc29d9a7011437ef9a7268bf144222cb6122e41ffc76db52a`。同目录加载 workshop.wad、detail.wad 和风扇模型。选择 3D 纹理，开启纹理过滤与静态缓存，关闭帧率上限及纹理和模型动画，模型距离设为 0。全图取景后沿相机方向前进 9,120 单位。窗口合成固定使用 Vulkan，3D 地图渲染器以程序日志为准。

在项目根目录用 PowerShell 执行下列命令。保留本机合成场景目录，三轮轮换先后顺序，优化前可使用同目录中留存的 `baseline_close.exe` 配合 opengl 参数。

```powershell
$qa = "build_qa/renderer-choice-x64"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_WIDGETS_RHI = "1"
$env:QT_WIDGETS_RHI_BACKEND = "vulkan"
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = (Resolve-Path "build_qa/view-api-rich-1210/scene/grid-rich.map").Path
$env:GAMS_BENCH_RICH = "1"
foreach ($api in "opengl", "vulkan") {
    $env:GAMS_BENCH_RENDERER = $api
    $env:GAMS_VIEW_BENCHMARK_IMAGE = "$PWD/$qa/recheck-$api.png"
    & "$qa/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark
}
```

本轮只测合成 MAP 和指定显卡。F5 已核对后端切换，未对 F5、真实地图、其他驱动或显卡做帧率比较。BSP 浏览仍使用 Vulkan。
