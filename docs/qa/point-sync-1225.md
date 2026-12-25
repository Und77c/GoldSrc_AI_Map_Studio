# 先移动点实体再移动固体

2026-12-25，工作区基于 `7db42e6`。[原有改动](../../build_qa/point-sync-1225/baseline.txt)共 431 项。本轮[差异](../../build_qa/point-sync-1225/changes.diff)以这些改动为起点。[独立测试版](../../build_qa/point-sync-1225/gams.exe)未替换主程序。

## 实测结果

在 arte_drift.map 副本中，先移动 #636 env_sprite，再选录屏中的 #460 func_group、Brush 310。修复前，4,363 个固体的草稿摘要都已过期，预览能动，放下时校验失败。修复后过期数为零。三个场景共提交 48 次，均保持新坐标，先前移动的点实体也保留了新坐标。

| 条件 | 独立操作成功次数 | 连续操作完成组数 | 实际放下成功次数 | 证据 |
| --- | ---: | ---: | ---: | --- |
| 修复前，水平视角 100% | 0/8 | 0/2 | 0/10 | [坐标](../../build_qa/point-sync-1225/beforeReal/positions.csv) · [失败记录](../../build_qa/point-sync-1225/beforeReal/result.log) |
| 修复后，同一水平视角 100% | 8/8 | 2/2 | 16/16 | [坐标](../../build_qa/point-sync-1225/afterReal/positions.csv) · [结果](../../build_qa/point-sync-1225/afterReal/result.xml) |
| 修复后，斜视角 100% | 8/8 | 2/2 | 16/16 | [坐标](../../build_qa/point-sync-1225/angled/positions.csv) · [结果](../../build_qa/point-sync-1225/angled/result.xml) |
| 修复后，斜视角 150% | 8/8 | 2/2 | 16/16 | [坐标](../../build_qa/point-sync-1225/angled150/positions.csv) · [结果](../../build_qa/point-sync-1225/angled150/result.xml) |

每种条件分别用 3D G 加滚轮、2D 右方向键移动点实体。每种起手方式都独立测试 G 和 X、Y、Z 各一次，再连做 G → X → Y → Z。修复前连续组在 G 就被拒绝，后面三步没有执行。水平视角受墙遮挡，用重新解析的坐标判定。斜视角另有[抓取前](../../build_qa/point-sync-1225/angled/G-chain-G-before.png)、[预览](../../build_qa/point-sync-1225/angled/G-chain-G-preview.png)、[放下后](../../build_qa/point-sync-1225/angled/G-chain-G-after.png)和[三轴拖动后](../../build_qa/point-sync-1225/angled/G-chain-Z-after.png)的截图。

100% 斜视角连续测试时，固体包围盒最小坐标从 `(-1136, 528, 400)` 变到 `(-1168, 496, 432)`，再沿三轴各移动 128，最终为 `(-1040, 624, 560)`。每次放下都等待后台处理结束并再等 150 ms，检查只产生一次修改，重新解析内存中的 MAP 字节，核对固体上下界、场景坐标、点实体 origin。逐次撤销固体操作后，草稿与仅移动点实体时逐字节相同。再撤销点实体后与原 MAP 字节一致。

## 条件与复现

Windows x64，MSVC 2022 Release，Qt 6 Widgets，Vulkan，RTX 5070，四视图，网格 16。地图含 848 条实体记录、4,363 个固体、175 个点对象。副本使用三个 WAD，模型从原资源目录只读加载。[原始清单](../../build_qa/point-sync-1225/input.csv)和[测试后校验](../../build_qa/point-sync-1225/verified.csv)一致。[测试程序](../../build_qa/point-sync-1225/arte.cpp)通过编辑器选区接口定位指定固体，用 Qt 发送按键、滚轮、左键放下和实际手柄像素拖动事件。没有测试手工点选命中率、保存到磁盘后重开、游戏内行为或性能变化。未运行全量回归、未打包。

单点坐标快速刷新现在会同步场景固体的草稿摘要，原始固体校验仍在。[合成用例](../../tests/integration/door_preview.cpp#L640)验证面数据复用、位移和撤销。[修复前](../../build_qa/point-sync-1225/beforeSmall/result.log)失败，[修复后](../../build_qa/point-sync-1225/afterSmall/result.log)通过。另在 [100%](../../build_qa/point-sync-1225/target1/result.log) 和 [150%](../../build_qa/point-sync-1225/target1.5/result.log) 各通过 5 项专项检查。[编译日志](../../build_qa/point-sync-1225/fixedBuild.log)有原有变量遮蔽警告。

在项目根目录运行下列 PowerShell 命令。使用已保留的[构建脚本](../../build_qa/point-sync-1225/build.cmd)、[专项配置](../../build_qa/point-sync-1225/focus.cmake)、[合成脚本](../../build_qa/point-sync-1225/check.ps1)和[副本测试脚本](../../build_qa/point-sync-1225/run.ps1)。重复运行请更换输出目录名。

```powershell
$b = 'build_qa/point-sync-1225'
& "$b/build.cmd"
$filter = 'Grab3D.PointOriginEditKeepsBrushGrabAndAxisDragCurrent:Grab3D.DoorHidesAxesPreviewsDistanceAndCommitsOnce:Grab3D.PointFollowsCameraAndEscapeOrFocusLossDiscards:Grab3D.LargeMapCachesMovingStrokesAndPublishesOneUndoableDrop:MoveAxes.PointSolidAndBrushEntityDragOnOneAxisAndUndo'
& "$b/check.ps1" -Tag repeat100 -Scale 1 -Filter $filter
& "$b/check.ps1" -Tag repeat150 -Scale 1.5 -Filter $filter
$env:ARTE_ANGLED = $null
& "$b/run.ps1" -Tag horizontalAgain
$env:ARTE_ANGLED = 1
& "$b/run.ps1" -Tag angledAgain
& "$b/run.ps1" -Tag angledAgain150 -Scale 1.5
```

## 清理核验

保留测试版、依赖、脚本、截图和测量记录。按[清单](../../build_qa/point-sync-1225/cleanup.csv)核对并移除 442 个本轮生成的文件，包括 MAP、WAD 副本和编译中间文件，文件长度合计 487,557,494 字节（约 465 MiB）。本轮编译进程占用的 11 个缓存文件在编译服务正常退出后清理。无遗留项。清理后运行 `gams.exe --smoke-test`，[启动检查](../../build_qa/point-sync-1225/smoke.log)退出码为 0。
