# 全图顶点编辑压力测试

2026-12-20。基线为 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 及[现有工作区](../../build_qa/vertex-stress-1220/baseline.txt)，52 个已改、17 个未跟踪文件，暂存区为空。本轮仅增加 GoogleTest 和说明，未修改编辑器代码、编译 BSP、启动游戏或打包发布。

## 结论

全图显示时单点持续拖动的中位数为 7–9 毫秒。一起移动 2,048 个顶点时，100% 和 200% 下两种视图的 96 次移动均超过 16.67 毫秒。8,192 个顶点时 96 次均超过 50 毫秒。全图 34,904 个顶点一起移动时，连续拖动、首次按下、松开都有明显停顿。16.67 毫秒是 60 Hz 一帧的参考时长，未测显示器真实帧率。这里的档位用于比较，不能确定精确的卡顿起点。

## 计时方法

- Windows x64，MSVC 2022，Qt 6.8.1，GoogleTest 1.15.2，Ninja Release。Windows 实窗请求 1600 × 960，四视图同时显示，程序回报 Vulkan 和 RTX 5070。Qt 缩放因子会改变视图的逻辑尺寸。100% 下输入视图为 500 × 332，200% 下为 181 × 172。
- 同一份合成 Valve 220 网格，66 列共 4,363 个方块，每个有 8 个独立角点。输入文件 SHA-256 为 `4E288705876642F70A5202EC2CBAC7143EE7E9049F432084BEFF7C6817A40F57`。全选固体后切入顶点工具，按需框选角点，最后一档包括不满一行的 7 个方块。
- 2D 从顶视图用 Alt 选底角，3D 从透视图直接按住相同底角。相机位于 (-3328,-4608,1792)，偏航 90°，俯仰 -45°，水平视角 90°。64 单位网格，各步相对起点向左移动 64、128、192、256、192、128、64、128、192、256、192、128 单位。每组连续两轮，每轮 12 步。
- 用 Qt 鼠标事件驱动实际视图。每步计时从派发移动到一次界面事件处理结束，含四视图更新。另记录输入视图连续绘制起点的间隔，每组 22 个间隔。按下和松开各计 2 个样本。抓图、哈希、撤销均在计时外。P95 取升序第 ⌈0.95 × N⌉ 项。不同步测量鼠标硬件到实际显示的延迟。

## 负载对照

每格为每步中位数 / P95，单位毫秒。见[逐组 CSV](../../build_qa/vertex-stress-1220/stress.csv)与[统计日志](../../build_qa/vertex-stress-1220/stats.log)。

| 同时移动顶点数 | 100% 2D | 100% 3D | 200% 2D | 200% 3D |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 7.9 / 16.2 | 7.3 / 16.6 | 8.3 / 17.4 | 7.3 / 16.4 |
| 512 | 12.4 / 18.7 | 11.6 / 17.8 | 12.1 / 21.0 | 11.3 / 18.1 |
| 2,048 | 23.1 / 29.2 | 22.8 / 30.1 | 24.0 / 33.0 | 22.6 / 30.3 |
| 8,192 | 67.2 / 75.5 | 64.2 / 72.8 | 70.0 / 78.8 | 68.2 / 74.4 |
| 34,904 | 266.4 / 282.6 | 269.2 / 299.1 | 280.8 / 363.2 | 282.4 / 309.5 |

200% 单点按下含刷新约 72–76 毫秒，松开约 63–65 毫秒。全选时按下约 132–152 毫秒，松开约 208–222 毫秒。仅鼠标移动事件的中位耗时就从约 1 毫秒增至 143 毫秒。3D 全图连续绘制间隔中位数约 280 毫秒。说明移动计算和后续刷新都值得排查。未对各内部函数逐个计时。

## 全图 34,904 个顶点一起移动

表中为移动中位数，单位毫秒。点击各档查看拖动到最后一步的截图。每档每种视图均重复两轮。

| 缩放 | 2D | 3D | 鼠标附近未检出红色的视图 |
| --- | ---: | ---: | --- |
| 100% | [266.4](../../build_qa/vertex-stress-1220/stress-1-67-2D.png) | [269.2](../../build_qa/vertex-stress-1220/stress-1-67-3D.png) | 无 |
| 125% | [259.8](../../build_qa/vertex-stress-1220/stress-1.25-67-2D.png) | [257.3](../../build_qa/vertex-stress-1220/stress-1.25-67-3D.png) | 3D |
| 150% | [265.0](../../build_qa/vertex-stress-1220/stress-1.5-67-2D.png) | [260.2](../../build_qa/vertex-stress-1220/stress-1.5-67-3D.png) | 2D、3D |
| 175% | [265.0](../../build_qa/vertex-stress-1220/stress-1.75-67-2D.png) | [263.2](../../build_qa/vertex-stress-1220/stress-1.75-67-3D.png) | 3D |
| 200% | [280.8](../../build_qa/vertex-stress-1220/stress-2-67-2D.png) | [282.4](../../build_qa/vertex-stress-1220/stress-2-67-3D.png) | 3D |

## 正确性与可见性

正式测试共 26 组、52 轮、624 次移动。38 轮全部断言通过，14 轮仅红色像素断言失败。每轮都完成移动、提交与撤销。移动时草稿版本保持不变，松开后版本只加一次，全部固体包围盒及受影响数量符合预期，撤销后原文逐字节恢复。同一负载下各轮 MAP 摘要一致。原始日志文件名见 CSV 的 log 列，均在 CSV 所在目录内。

[试跑](../../build_qa/vertex-stress-1220/check-1-8-2D.log)发现全图缩小时多个选中点的深色边框互相覆盖，鼠标所在像素可能为 #332e26。正式单点测试仍要求中心为红色，多点允许中心为边框，但周围横纵各 3 个逻辑像素内必须能找到选中红色。200% 的 [2D 全图](../../build_qa/vertex-stress-1220/stress-2-67-2D.log)两轮均检出 7 个红色像素，[3D 全图](../../build_qa/vertex-stress-1220/stress-2-67-3D.log)两轮均为 0。除表中全图情况外，200% 的 3D 在 [2,048](../../build_qa/vertex-stress-1220/stress-2-16-3D.log) 和 [8,192](../../build_qa/vertex-stress-1220/stress-2-32-3D.log) 个顶点时也各失败两轮。这个问题只针对采样落点附近的可见性，不能据此认定全屏无红点。失败检查已保留。

200% 下另跑[五项顶点对照](../../build_qa/vertex-stress-1220/controls.log)，包括普通重叠选择、缩放、3D 拖动、提交和撤销，均通过。[测试版（已清理）](refine-1224.md#archive-vertex-stress-1220)启动自检通过，目录未发现 OpenGL 模块。未验证真实地图、其他 GPU、自由手势或所有观察角度。MAP 编辑视图不使用编译后 BSP 的 PVS，本轮没有游戏内掉帧视点。

## 复现

在 VS 2022 x64 开发者 PowerShell 的项目根目录使用独立测试目录。仅测试 MAP 编辑，不需要将地图编译成 BSP。

```powershell
$b = 'build_qa/vertex-stress-1220-repro'
New-Item -ItemType Directory "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 6 --target gams_ui_tests gams
$env:GAMS_VERTEX_STRESS = "$pwd/$b/grid.map"
@'
import os
from tools.performance.brush_stress import box
with open(os.environ["GAMS_VERTEX_STRESS"],"x") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4363):
        f.write("\n".join(box(i//66*208+i%66))+"\n")
    f.write("}\n")
'@ | python -B -
foreach ($scale in '2','1','1.25','1.5','1.75') {
    $env:QT_SCALE_FACTOR = $scale
    $sides = if ($scale -in '2','1') {67,0,8,16,32} else {67}
    foreach ($side in $sides) {
        $env:GAMS_VERTEX_SIDE = "$side"
        foreach ($view in '2D','3D') {
            $env:GAMS_VERTEX_VIEW = $view
            $log = "$b/stress-$scale-$side-$view.log"
            $env:GAMS_VERTEX_STRESS_IMAGE = if ($side -eq 67) {"$pwd/$b/stress-$scale-$side-$view.png"} else {$null}
            & "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective --gtest_repeat=2 *> $log
            $code = $LASTEXITCODE
            $match = (Select-String -Path $log -Pattern 'move-us ' | Select-Object -First 1).Line
            "$log code=$code $match"
            if ($code -ne 0) {Get-Content $log | Select-String "error:" | Select-Object -First 2}
        }
    }
}
```

另在新进程设置相同 Qt 环境，执行以下顶点对照。上面出现的红色像素失败会返回非零退出码，脚本继续采集其他组并保留每份日志。

```powershell
$env:QT_SCALE_FACTOR = '2'
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.SelectedCornerAndMidpointStayAboveTheOtherBrushAtBothDepths:BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking:BrushReshape.PerspectiveHandlesCommitOneCornerDrag:BrushReshape.IndexedVertexDragMatchesTheSmallSelectionAndUndoesExactly:BrushReshape.VertexCommitSharesUnchangedPrefixAndRelocatesFollowingFaceSpans"
```

## 清理核验

保留报告、原始日志、CSV、截图、测试源码、样例生成命令和测试版。核对[文件清单](../../build_qa/vertex-stress-1220/rebuildable.csv)后删除合成 MAP、测试运行器和编译中间文件。首轮 446 个，另 14 个分析器缓存解除占用后已清理，共 460 个、575,595,253 字节（548.93 MiB）。清单无残留，[启动自检](../../build_qa/vertex-stress-1220/smoke-clean.log)通过，程序摘要与清理前一致。Git 差异检查通过，暂存区为空。
