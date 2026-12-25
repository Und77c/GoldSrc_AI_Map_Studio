# arte_drift.map · 多次快速 G 抓取专项验证

2026-12-25，Windows x64。**新版实测 82 组共 368 笔，最长连续 12 笔，均完整执行。** 两个测试区域内，旧版在不等待的 6 次和 12 次尝试中都只完成 2 笔。正常移动单步、首次进入 G 和放下一串操作是三个不同的计时区间。

## 测得的停顿

从第一笔放下到这一串后台任务及视图刷新完成，用 1 毫秒精确定时器记录最大界面响应间隔。表中每行对多组响应间隔取中位数、P95 和最大值。总耗时包含后台处理和组内输入，单位为毫秒。P95 按向上取整的样本排名计算，小样本的 P95 可能等于最大值。

| 版本和操作 | 正式组数 | 停顿中位数 | P95 | 最长停顿 | 整组总耗时中位数 |
|---|---:|---:|---:|---:|---:|
| 旧版立即确认 2 笔 | 24 | 39.82 | 42.27 | 42.58 | 144.89 |
| 新版立即确认 2 笔 | 24 | 23.83 | 26.46 | 26.87 | 121.55 |
| 旧版第 2 笔跨后台更新继续抓取 | 16 | 37.54 | 41.67 | 41.67 | 141.89 |
| 新版第 2 笔跨后台更新继续抓取 | 16 | 25.46 | 29.75 | 29.75 | 139.98 |
| 旧版逐笔等待 6 笔 | 12 | 42.01 | 46.79 | 46.79 | 396.60 |
| 新版立即确认 6 笔 | 12 | 26.93 | 29.78 | 29.78 | 318.94 |
| 新版每次接续前等待 23 毫秒，6 笔 | 12 | 24.48 | 26.31 | 26.31 | 316.79 |
| 新版第 6 笔跨后台更新继续抓取 | 12 | 29.79 | 33.44 | 33.44 | 324.45 |
| 旧版逐笔等待 12 笔 | 6 | 42.71 | 43.65 | 43.65 | 775.55 |
| 新版立即确认 12 笔 | 6 | 27.79 | 30.72 | 30.72 | 596.33 |

同样的快速两笔操作，界面停顿中位数减少约 40%，跨更新继续抓取减少约 32%。后者的整组完成时间变化很小。旧版直接连按 [6 次](../../build_qa/grab-queue-1225/pre-6-455/result.log)和 [12 次](../../build_qa/grab-queue-1225/pre-12-636/result.log)均在首组的修订数检查失败。长序列只有逐笔等待能提供旧版完整对照，输入节奏不同，不据此推算纯性能收益。

[新版合计](../../build_qa/grab-queue-1225/total.log)中，82 组放下期间的最大响应间隔中位数 25.30，最长 33.44，全部超过 16.67，均未超过 50。984 次连续移动单步中位数 10.65，最慢 15.41，均有 3D 更新。首次按 G 到刷新中位数 33.49，最长一次 61.39。仅看直接两笔的首抓，旧版 33.96，新版 34.61。首次抓取仍可能短暂停顿。长队列会分批显示落点，12 笔整组完成最长 625.41 毫秒，期间仍可接收输入。详见[分区分项数据](../../build_qa/grab-queue-1225/comparison.csv)和[结果核对](../../build_qa/grab-queue-1225/analysis.log)。

## 复现与正确性

- [真实选区](../../build_qa/grab-queue-1225/selection.csv)来自 #455 和 #636 附近。每轮只选一次，同时保持 512 个固体（1 个世界固体、511 个实体固体，按 Brush 计数）及 64 个点实体。地图含 4,363 个固体、175 个点对象、38 个已加载模型实例。窗口 1920 × 1040，3D 视图 660 × 372，缩放 100%，网格 16。MSVC 2022 Release、Qt 6.8.1、Ryzen 5 5600X、[Vulkan / RTX 5070](../../build_qa/grab-queue-1225/post-12-455/stderr.log)。MAP 和三个 WAD 使用独立副本，模型目录只读。[原文件清单](../../build_qa/grab-queue-1225/input.csv)和[结束校验](../../build_qa/grab-queue-1225/verified.csv)一致。
- 每个序列的第一笔先调整相机位置、方向和滚轮 12 步，再左键放下。其后每次按 G、调整两次滚轮并放下。第二笔反向，其余顺向，组间正反交替。跨更新模式下最后一笔先滚一格，前面的任务完成后再滚一格并放下。每个区域每种模式先预热一组，预热不计入耗时统计。
- 每组检查修订数、576 个成员、模型变换、固体来源和场景，再重新解析内存中的 MAP 核对全部固体边界和点坐标。未选对象位移为零，选中对象最大相对误差 0.00223 个地图单位以内。每组最终地图摘要与对照一致。每轮最后一组还逐笔撤销对照完整地图摘要，然后逐笔重做。可查 [12 笔操作数据](../../build_qa/grab-queue-1225/post-12-455/actions.csv)、[撤销记录](../../build_qa/grab-queue-1225/post-12-455/history.csv)和[旧版逐笔参考](../../build_qa/grab-queue-1225/ref-12-455/history.csv)。未观察到漏操作、丢选或数据回弹。没有逐帧检查所有对象的像素。
- [合成用例修复前](../../build_qa/grab-queue-1225/red.log)复现取消未放下的一笔时丢失前面输入。新增测试连续确认 6 笔再取消第 7 笔，逐笔撤销核对落点。最终 [10 项专项测试](../../build_qa/grab-queue-1225/green3.xml)全部通过。未运行全量回归、打包或替换主程序。

## 实现与边界

[编辑器](../../apps/desktop/map_editor.cpp)分别保管未放下的抓取和已确认的操作。每笔使用记录的相机、滚轮和吸附步长，按前一笔实际几何重新计算中心。后台只准备这一批最终位置的投影，保留每笔有效移动的单独草稿。接续抓取可保留不含移动对象的二维背景，移动线框和模型位置按新的场景刷新。实体索引只在原显示版本与这批平移的起点匹配时复用。

本次实测针对普通后台平移和固定远景。x64 每批最多四笔，其余顺序接续。32 MiB 以上的 MAP 逐笔接续。未测 x86、超过 32 MiB 的文档、其它显卡、任意长输入以及后台等待期间持续 WASD 转向。

## 构建与命令

工作区基于 7db42e6，保留[原工作区状态](../../build_qa/grab-queue-1225/baseline.txt)、[本轮产品差异](../../build_qa/grab-queue-1225/queue.patch)、[最终源码校验](../../build_qa/grab-queue-1225/source.csv)、[专项测试源码](../../build_qa/grab-queue-1225/arte.cpp)和[构建配置](../../build_qa/grab-queue-1225/focus.cmake)。旧版在本轮产品修改前构建。新旧版使用相同测试源码。[测试脚本](../../build_qa/grab-queue-1225/series.ps1)调用[单轮脚本](../../build_qa/grab-queue-1225/run.ps1)。每轮保留 actions.csv、motion.csv、history.csv、result.xml 和日志。以下命令从项目目录执行，重测请使用新的独立 QA 目录和结果目录。清理中间文件后需重新配置构建。

```powershell
$b='build_qa/grab-queue-1225'
# 基线
& "$b/build.cmd"
Copy-Item "$b/gams_ui_tests.exe" "$b/before_move.exe"
& "$b/series.ps1" -Before
# 修改后
& "$b/again.cmd"
& "$b/gams_ui_tests.exe" '--gtest_filter=Grab3D.Regrab*:Grab3D.LargeMapCaches*:Grab3D.PointOriginEdit*:Grab3D.PointGroupAndMixed*:Grab3D.RenderedObjects*:Grab3D.DoorHides*:MoveAxes.PointThenLarge*:Grab3D.PointFollows*:Grab3D.Unsnapped*:Grab3D.MouseTurn*'
& "$b/series.ps1"
foreach ($zone in 455,636) {
    $env:RAPID='held'
    $env:STROKES=2
    & "$b/run.ps1" "oldheld-2-$zone" 8 $zone -Before
    & "$b/run.ps1" "newheld-2-$zone" 8 $zone
    $env:RAPID='burst'
    $env:STROKES=12
    try { & "$b/run.ps1" "pre-12-$zone" 1 $zone -Before }
    catch { Get-Content "$b/pre-12-$zone/result.log" }
}
python "$b/compare.py"
python "$b/total.py"
```

[统计和摘要比较脚本](../../build_qa/grab-queue-1225/compare.py)及[合计脚本](../../build_qa/grab-queue-1225/total.py)可以用保留的测量数据重新运行。

## 清理核验

[清理记录](../../build_qa/grab-queue-1225/cleanup.csv)共 442 个文件，按文件长度合计释放 502,404,194 字节（约 479.13 MiB）。包括本轮 MAP 和 WAD 副本、旧版对照程序、编译中间文件及临时缓存。保留当前专项测试程序、运行依赖、测试源码、脚本、日志及测量数据。
