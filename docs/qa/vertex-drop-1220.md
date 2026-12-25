# 全图批量顶点松开与连续操作测试

2026-12-20。起点为 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 和[本轮原有工作区](../../build_qa/vertex-drop-1220/baseline.txt)，54 个已改、20 个未跟踪文件，暂存区为空。保留既有改动。仅在独立测试目录处理合成 MAP，未启动游戏、编译 BSP、打包或发布。

## 改动与取舍

- 直接在每个鼠标位置发起完整校验时，[200% 3D 跟踪样本](../../build_qa/vertex-drop-1220/quick-2-67-3D.log)松开约 27 毫秒，连续移动每步却增加到约 25 毫秒。最终版在位置不变约 16 毫秒后才尝试准备。快速松开直接校验，用户不必等待定时器。
- 对至少 512 个固体的整批平移，且 Qt 报告至少 6 个可用逻辑处理器时，视口在独立草稿中准备最后位置的 MAP 和网格。编辑范围、完整世界固体、校验和分段条件沿用[上一版](vertex-release-1220.md)。再次移动和 Esc 会取消过期任务，分段处理在多个阶段检查取消标志。松开时检查文档、版本、原始场景、选区、偏移及贴图锁定等设置，只有匹配的结果才可以提交一次。尚未完成时仍须等校验通过。
- 松开事件带有末次位移时，已有整批预览可直接进入最终位置校验，省去绘制中间预览。只有逐面确认材质相同时才略过重复统计。Vulkan 在同一批量顶点视图沿用动态绘制，视角改变后恢复原缓存策略。2D 和 3D 仍显示本次提交后的几何。
- [诊断样本](../../build_qa/vertex-drop-1220/settled-2-67-3D.log)显示，75 毫秒停留后可直接接收提前准备的结果。该样本只用于分析，正式统计关闭跟踪。

## 实测条件与口径

Windows x64、MSVC 2022、Qt 6.8.1、GoogleTest 1.15.2、Ninja Release。实窗请求 1600 × 960，四视图同时打开，3D 回报 Vulkan 与 RTX 5070。输入为 66 列、4,363 个合成方块，文件 SHA-256 为 `4E288705876642F70A5202EC2CBAC7143EE7E9049F432084BEFF7C6817A40F57`。相机 (-3328,-4608,1792)，偏航 90°、俯仰 -45°、水平视角 90°。2D 顶视图按 Alt 与 3D 透视图拖动相同底角。网格 64 单位，相对起点向左移动 64、128、192、256、192、128、64、128、192、256、192、128 单位。

- 正式对比沿用[上一轮完整数据](../../build_qa/vertex-release-1220/stress.csv)。26 组，每组 2 轮，合计 52 轮、624 步。100% 和 200% 跑五档选区，125%、150%、175% 另跑全选。每组 2 次松开、24 次移动、22 个输入视图绘制间隔。松开前留存末步截图。另在本轮先用相同旧版实现复测两档全选，增加下一次拖动和快速松开计时。
- 专项追加 52 轮，省去松开前的额外截图。每轮先以最后一次移动的位置松开，核对结果，再次按下、拖动并取消，最后测试松开事件携带一个尚未绘制的新位置，核对两次撤销。其中 0 和 75 毫秒各 24 轮，100%、200% 每视图各 3 轮，其余三档各 2 轮。20 毫秒只在 200% 下每视图各 2 轮。0、20、75 毫秒为 `QTest::qWait` 的请求值，0 表示不主动停留，均不计入松开耗时。停留前已有上一帧绘制时间。
- 松开总耗时从派发 Qt 松开事件至处理一次界面事件结束，含提交和四视图刷新。单独的事件处理时间不含随后重绘。再拖首步含按下、第一步移动和一轮界面更新。在这之前还有抓图和结果校验，单独计时。P95 取排序后的第 ⌈0.95 × N⌉ 个样本。

## 结果

新版 52 轮常规压测和 52 轮专项全部通过，26 组最终 MAP 的 SHA-256 与上版逐组一致。核对全部固体位置、红点中心、单次提交、取消与撤销。保留[逐组 CSV](../../build_qa/vertex-drop-1220/stress.csv)、[逐轮专项数据](../../build_qa/vertex-drop-1220/drop-samples.csv)、[统计日志](../../build_qa/vertex-drop-1220/stats.log)、[前后校验](../../build_qa/vertex-drop-1220/comparison.log)和[同档比较](../../build_qa/vertex-drop-1220/matched.log)。原始日志与 CSV 同目录，索引见各表的 log 列。

### 松开前不额外抓图

下表均为毫秒。第一列是测试人为加入的停留，松开后的等待单独计时。停留实验用于看提前准备能省多少工作，日常操作不需要特意停住鼠标。

| 停留及版本 | 缩放 | 轮数 | 松开中位 / P95 | 最慢一次 | 再拖首步中位 | 松开时改变位置中位 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 旧版 0 ms | 200% | 4 | 63.1 / 63.7 | 63.7 | 30.9 | 72.8 |
| 新版 0 ms | 全五档 | 24 | 51.6 / 53.8 | 56.7 | 18.7 | 53.4 |
| 新版 20 ms | 200% | 4 | 28.6 / 29.3 | 29.3 | 17.5 | 54.0 |
| 新版 75 ms | 全五档 | 24 | 25.7 / 26.9 | 29.1 | 18.6 | 53.6 |

仅对比 200% 立即松开，旧版 4 轮中位 63.1 毫秒，新版 6 轮中位 49.4 毫秒。再次拖动首步由 30.9 降到 17.7 毫秒，松开事件携带新位置由 72.8 降到 52.2 毫秒。松开后另行抓图两版中位均为 10.0 毫秒。单档样本较小。

### 沿用上轮口径，松开前留存截图

全选 20 次松开的中位数从 63.9 降至 61.7 毫秒，P95 从 73.7 降至 65.7 毫秒，最大值从 77.8 降至 65.9 毫秒。100% 和 200% 同档合计，本轮重建旧版复测 8 次中位 61.6 毫秒，新版 8 次中位 49.2 毫秒。125%–175% 三档在松开前抓图时中位 62.6 毫秒，取消该次抓图时中位 52.8 毫秒。两组都在松开后重新检查红点。两种测量方式分开报告，不把差值全部归因于某个函数。

各格为上轮 → 本轮，单位毫秒。未注明 P95 的列为中位数。全选 34,904 个顶点，每组只有两次松开。

| 缩放与视图 | 松开含刷新 | 松开事件 | 移动含刷新 | 移动 P95 | 绘制间隔 | 间隔 P95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 100% 2D | 58.5 → 50.3 | 31.9 → 34.0 | 17.7 → 18.0 | 23.0 → 26.0 | 17.8 → 17.9 | 19.0 → 18.8 |
| 100% 3D | 59.3 → 48.6 | 32.1 → 31.6 | 17.4 → 16.7 | 26.5 → 22.9 | 17.4 → 16.7 | 26.7 → 23.0 |
| 125% 2D | 72.2 → 63.6 | 32.0 → 32.8 | 18.3 → 19.2 | 27.6 → 25.5 | 18.5 → 19.1 | 19.6 → 20.2 |
| 125% 3D | 67.5 → 65.6 | 32.7 → 34.0 | 18.2 → 18.4 | 29.2 → 26.6 | 18.1 → 18.4 | 27.8 → 27.0 |
| 150% 2D | 73.4 → 62.6 | 33.6 → 32.8 | 18.2 → 18.1 | 25.7 → 22.9 | 18.1 → 18.2 | 19.4 → 19.5 |
| 150% 3D | 63.9 → 62.8 | 32.7 → 31.7 | 17.0 → 17.4 | 26.0 → 27.5 | 17.1 → 17.2 | 26.4 → 27.9 |
| 175% 2D | 73.6 → 63.4 | 34.6 → 33.9 | 17.6 → 18.9 | 24.6 → 26.9 | 17.6 → 18.9 | 18.9 → 22.5 |
| 175% 3D | 63.7 → 61.0 | 32.7 → 31.1 | 16.4 → 16.4 | 25.6 → 25.3 | 16.5 → 16.4 | 26.0 → 25.6 |
| 200% 2D | 59.9 → 48.8 | 33.4 → 32.2 | 17.0 → 17.2 | 24.2 → 26.6 | 17.1 → 17.1 | 18.2 → 18.9 |
| 200% 3D | 62.7 → 50.0 | 35.4 → 33.0 | 16.5 → 16.2 | 24.7 → 25.5 | 16.4 → 16.3 | 25.3 → 26.1 |

全选移动 240 步的中位耗时 17.5 → 17.7 毫秒，P95 为 25.6 → 26.0 毫秒，绘制间隔 P95 为 19.9 → 22.5 毫秒。连续拖动未证明提速。全负载 624 步中超过 16.67 毫秒的从 225 次变为 210 次，两版无超过 50 毫秒的移动。其他选区松开中位耗时如下。

| 移动顶点数 | 样本数 | 原中位（毫秒） | 新中位（毫秒） |
| ---: | ---: | ---: | ---: |
| 1 | 8 | 43.3 | 43.6 |
| 512 | 8 | 49.6 | 48.4 |
| 2,048 | 8 | 52.2 | 53.4 |
| 8,192 | 8 | 48.2 | 35.8 |

### 画面与回归

- 10 组全选末步截图的文件哈希与上版一致，且每组与松开后的截图一致。见[逐图核对](../../build_qa/vertex-drop-1220/images.log)和 200% 松开后 [2D](../../build_qa/vertex-drop-1220/stress-drop-2-67-2D.png)、[3D](../../build_qa/vertex-drop-1220/stress-drop-2-67-3D.png)。远距离下相邻红点连成色块。
- [回归日志](../../build_qa/vertex-drop-1220/ui.log)和 [XML](../../build_qa/vertex-drop-1220/ui.xml)中 105 项通过、0 项失败、3 项条件跳过，另有 5 项禁用。两项需要合成网格的跳过项已单独通过，包括上述顶点测试及[固体操作](../../build_qa/vertex-drop-1220/solid.log)。未使用外部岩壁地图。局部边拖动和撤销的 [100%](../../build_qa/vertex-drop-1220/local-1.log)、[200%](../../build_qa/vertex-drop-1220/local-2.log)均通过。
- MAP、F5 与 BSP 浏览的 Vulkan 回归通过，旧 OpenGL 选项未改变主视口渲染器。测试目录[未检出 OpenGL 模块](../../build_qa/vertex-drop-1220/modules.log)。[初始构建](../../build_qa/vertex-drop-1220/build.log)、[最终构建](../../build_qa/vertex-drop-1220/final-build.log)及[测试版（已清理）](refine-1224.md#archive-vertex-drop-1220)的[启动检查](../../build_qa/vertex-drop-1220/smoke.log)通过。

## 限制

仍有短暂停顿，特别是快速松开、最后位置改变或尚未完成校验时。没有验证物理鼠标到屏幕的端到端延迟、真实地图、低核心数设备、其他显卡、超大混合实体地图或长时间运行。

## 清理核验

核对路径、链接、文件长度和占用情况，按[本轮生成清单](../../build_qa/vertex-drop-1220/rebuildable.csv)清理合成网格、过程截图、测试运行器、缓存和编译中间文件。移除 468 项，按文件长度合计 577,961,415 字节（551.19 MiB），清单剩余 0 项。保留正式截图、测量数据、测试程序和运行依赖。两份 CSV 引用的 54 个不同日志均存在。[清理后启动检查](../../build_qa/vertex-drop-1220/smoke-clean.log)退出码 0，程序 SHA-256 未变。

## 复现命令

在 VS 2022 x64 开发者 PowerShell 的项目根目录使用独立测试目录。仅测试 MAP 编辑，不需要将地图编译成 BSP。

```powershell
$b = 'build_qa/vertex-drop-1220-repro'
New-Item -ItemType Directory "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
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
            $env:GAMS_VERTEX_DROP_IMAGE = if ($side -eq 67) {"$pwd/$b/stress-drop-$scale-$side-$view.png"} else {$null}
            & "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective --gtest_repeat=2 *> $log
            $code = $LASTEXITCODE
            $match = (Select-String -Path $log -Pattern 'move-us ' | Select-Object -First 1).Line
            "$log code=$code $match"
            if ($code -ne 0) {Get-Content $log | Select-String "error:" | Select-Object -First 2}
        }
    }
}
$env:GAMS_VERTEX_RELEASE_JUMP = '1'
$env:GAMS_VERTEX_NO_GRAB = '1'
$env:GAMS_VERTEX_DROP_IMAGE = $env:GAMS_VERTEX_STRESS_IMAGE = $null
foreach ($mode in 'fast','hold','short') {
    $env:GAMS_VERTEX_HOLD_MS = @{fast='0';hold='75';short='20'}[$mode]
    $scales = if ($mode -eq 'short') { '2' } else { '2','1','1.25','1.5','1.75' }
    foreach ($scale in $scales) {
        $n = if ($mode -eq 'short' -or $scale -notin '2','1') { 2 } else { 3 }
        $env:QT_SCALE_FACTOR = $scale
        $env:GAMS_VERTEX_SIDE = '67'
        foreach ($view in '2D','3D') {
            $env:GAMS_VERTEX_VIEW = $view
            & "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective "--gtest_repeat=$n" *> "$b/$mode-$scale-67-$view.log"
        }
    }
}
Remove-Item Env:GAMS_VERTEX_NO_GRAB,Env:GAMS_VERTEX_HOLD_MS,Env:GAMS_VERTEX_RELEASE_JUMP,Env:GAMS_VERTEX_STRESS,Env:GAMS_VERTEX_STRESS_IMAGE,Env:QT_SCALE_FACTOR -ErrorAction SilentlyContinue
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:BrushReshape.*:VertexDock.*:WireRasterTest.*:CommandBarGeometry.*:EditorLayoutTest.*Grid*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BspWorkspace.Vulkan*:BspTransfer.Vulkan*" "--gtest_output=xml:$b/ui.xml"
$env:GAMS_BRUSH_GRID = "$pwd/$b/grid.map"
& "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGridDragNudgeAndDuplicate
$env:GAMS_VERTEX_GRID = $env:GAMS_BRUSH_GRID
$env:GAMS_VERTEX_DRAG = $env:GAMS_LOAD_TRACE = '1'
foreach ($scale in '1','2') {
    $env:QT_SCALE_FACTOR = $scale
    & "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking
}
Start-Process "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```
