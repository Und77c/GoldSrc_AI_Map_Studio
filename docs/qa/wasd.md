# MAP 3D 视图 WASD 移动测试

## 条件与复现

2026-12-20，在 8d95164 和工作区已有改动上测试，开始时 81 个已跟踪文件有修改，无暂存改动。MSVC 2022 x64 Release、Qt 6.8.1、Windows 原生窗口，实测 Vulkan、RTX 5070、119.982 Hz。只用合成数据和独立的测试设置。保留[测试程序（已清理）](refine-1224.md#archive-wasd)，未更新启动脚本、打包或发布。

旧版 MapViewport 每隔 16 ms 更新一次相机，按键开始时先走固定的 16 ms，后续逐次取整毫秒。W 与 S 或 A 与 D 同时按住时，定时器遇到零方向就停止，松开其中一个键只移除按键。合成房间中两组均在松开一个键后 500 ms 内没有继续移动。[旧版失败日志](../../build_qa/wasd/before.log)

新版以屏幕刷新周期累计下一次更新时间，慢帧后跳过错过的时点。移动按高精度实耗时间计算，第一步不再预走，换键和松键也计算末段。斜向继续归一化。按键抵消、全部松开或失焦时停表。启用限帧时参考原绘制上限，低帧率时最多间隔 50 ms 采样输入，绘制仍受原上限约束。

## 实测

窗口 1240 × 800，透视区 320 × 252，合成地形 1,840 个固体。每版从 (-1800, 0, 140) 开始，水平角 0°，俯仰角 -10°，水平视角 85°，默认速度 1000、加速 500 ms。每次按住 W 两秒，重复三次。回到同一视点后交替点选两侧固体 30 次，逐次核对世界实体。以下时间单位为毫秒，按最近秩取中位数及 P95。

| 项目 | [旧版](../../build_qa/wasd/before.csv) | [新版](../../build_qa/wasd/focus.csv) | [新版复测](../../build_qa/wasd/confirm.csv) |
| --- | ---: | ---: | ---: |
| 重绘间隔数 | 372 | 714 | 715 |
| 重绘间隔中位数 | 16.0034 | 8.3150 | 8.3581 |
| 重绘间隔 P95 | 16.7304 | 9.6691 | 9.6228 |
| 点选耗时中位数 | 0.2323 | 0.2356 | 0.2329 |
| 点选耗时 P95 | 0.3773 | 0.4050 | 0.4748 |

重绘间隔取相邻 Qt Paint 事件开始时刻之差。点选计时覆盖同步鼠标按下和释放，未计入后续重绘。点选中位数接近，P95 略有增加，未证明点选提速。每轮移动后图像变化，恢复视点后图像相同。[旧版画面](../../build_qa/wasd/before.csv.png)与[新版画面](../../build_qa/wasd/focus.csv.png)的 SHA-256 相同。[新版日志](../../build_qa/wasd/focus.log)和[复测日志](../../build_qa/wasd/confirm.log)两项均通过。

[相关回归](../../build_qa/wasd/regress.log) 35/35 通过，包含旧 OpenGL 偏好下 MAP、F5 使用 Vulkan，以及 BSP 的 Vulkan 飞行和点选。测试目录没有 OpenGL 模块。[105,880 固体合成地形](../../build_qa/wasd/rush.log)单测通过，新版 [flight 段](../../build_qa/wasd/rush.csv) 237 个间隔，中位数 8.4069、P95 9.3326。未对该大场景做旧版对照。

## 异常与未验证项

新版早期三次采样中途停止重绘，后续某轮记录为零，其中一次换向及失焦断言也失败。[第一次](../../build_qa/wasd/after.log)、[第二次](../../build_qa/wasd/after2.log)、[第三次](../../build_qa/wasd/after3.log)未纳入有效时长统计。未记录当时焦点，原因未确认。随后只给测速增加起始焦点和中途失焦检查，两次完整采样均通过。首次编译中 QWidget 同名方法被遮蔽，已显式限定 QWidget::screen。单独运行测试程序需在 PATH 加入 .deps/bin 以加载 Qt6Test。

未测实际显示器上屏时间、硬件输入延迟、真实地图、其他刷新率的实体显示器或 x86。未估算实际游戏帧率。F5 物理和 BSP 移动代码没有改动。

## 复测命令

在项目根目录运行。首次旧版采样在修改移动代码前完成。脚本为每个标签新建 CSV，重复运行请选择新标签。[构建命令](../../build_qa/wasd/build.cmd)使用本地依赖和 Ninja。[测量脚本](../../build_qa/wasd/measure.ps1)汇总样本。

```powershell
$qa = 'build_qa/wasd'
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:TEMP = "$pwd/$qa/tmp"
$env:TMP = $env:TEMP
& "$qa/build.cmd"
& "$qa/measure.ps1" repeat1
& "$qa/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.PerspectiveFlight*:EditorLayoutTest.NavigationAndTools*:EditorLayoutTest.GridCameraGuide*:EditorLayoutTest.RestoreModeAndDraw*:EditorLayoutTest.MagnifierLeaves*:EditorLayoutTest.WalkingDoes*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.VulkanWorldWalk*:EditorLayoutTest.WalkKeysPersist*:EditorLayoutTest.FourViewsSplit*:ViewPerformance.*Pacing*:ViewPerformance.*Refresh*:ViewPerformance.*Desktop*:ViewPerformance.*Deadline*:ViewPerformance.*LateFrames*:ViewPerformance.AnimatedViewport*:ViewPerformance.PerspectiveFlight*:BspWorkspace.VulkanFrameRate*:BspWorkspace.VulkanNamedLabels*:EditorWalkControls.*'
$env:GAMS_RUSH_CSV = "$pwd/$qa/rush-repeat1.csv"
& "$qa/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.ShadedRush105880'
```

## 清理与核验

按[生成清单](../../build_qa/wasd/manifest.csv)和[清理清单](../../build_qa/wasd/cleanup.csv)逐项核对路径、链接、占用和文件长度。编译服务退出后再次处理其占用的 11 个缓存文件。共删除本轮 456 个中间文件及缓存，复查均已移除，按文件长度合计释放 537,357,135 字节。合成地图随临时目录自动移除。保留测试版、依赖、测量记录、截图、日志和复测脚本。
