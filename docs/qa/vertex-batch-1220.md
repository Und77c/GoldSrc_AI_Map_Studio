# 全图批量拖动、松开鼠标和红点重叠

2026-12-20。起点是 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 加[工作区原有改动](../../build_qa/vertex-batch-1220/baseline.txt)，53 个已改文件、18 个未跟踪文件，暂存区为空。保留原有变更。[上轮报告](vertex-stress-1220.md)与[优化前数据](../../build_qa/vertex-stress-1220/stress.csv)作为同场对照。

## 复现与改动

- 旧版在 200% 的 3D 全选拖动中，锚点是深色边线，附近红色像素为 0。加强中心像素断言后先在旧版[复现失败](../../build_qa/vertex-batch-1220/before-2-67-3D.log)，见[修改前截图](../../build_qa/vertex-batch-1220/before-2-67-3D.png)。原来最后绘制的另一个选中方块仍可覆盖前一个红点。
- `MapViewport::drawVertexHandles` 将选中点放在普通点和边之上。密集时 `VertexStamps::drawSelection` 合并选中方块的内部与边框，内部优先。普通绘制路径最后补齐所有选中中心。不同投影、选区、可见组或几何变化重新检查缓存。
- `translateVertexPreview` 只加速涉及至少 32 个固体和 64 个顶点、所有涉及固体的每个角都命中编辑容差的平移。每步按原坐标和当前偏移重算预览，处理贴图锁定。完整可见的密集 2D 选中层可平移复用，3D 继续投影。局部变形或越界走常规检查。
- 松开时再对平移做完整的形状验证。达到 512 个固体和 512 个顶点时，`BrushReshape::dragSelection` 分片检查，按场景顺序合并。大范围变更按最终字节偏移复用已解析的单个固体，外层解析器仍检查边界和字节。局部改动优先复用未修改的原文。四视图共用更新后的顶点与边。

## 实测方法

Windows x64、MSVC 2022、Qt 6.8.1、GoogleTest 1.15.2、Ninja Release。实窗请求 1600 × 960，四视图同时显示，3D 报告 Vulkan 和 RTX 5070。输入为 66 列共 4,363 个合成方块，SHA-256 为 `4E288705876642F70A5202EC2CBAC7143EE7E9049F432084BEFF7C6817A40F57`。2D 在顶视图按 Alt 选底角，3D 从相同底角直接拖动。相机 (-3328,-4608,1792)，偏航 90°、俯仰 -45°、水平视角 90°。每次向左相对起点移动 64、128、192、256、192、128、64、128、192、256、192、128 单位。

各组两轮，记录 24 步移动、22 个输入视图绘制间隔、按下和松开各 2 次。计时从派发 Qt 鼠标事件到处理一次界面事件结束，包含四视图刷新。P95 取升序第 ⌈0.95 × N⌉ 项。抓图、内容校验、再次拖动取消、撤销均在计时外。每档松开仅两次，不能单凭该档判断偶发长停顿。

## 结果

52 轮全部通过。26 组最终 MAP 的 SHA-256 与上轮逐组相同，变化范围、一次提交和撤销后原始字节均通过。上轮 44 轮中心为深色边框，其中 14 轮附近找不到红色。本轮每轮在末步和松开后都命中红色中心。全选的 20 轮还验证了再次拖动并取消。见[逐组 CSV 与日志索引](../../build_qa/vertex-batch-1220/stress.csv)、[统计](../../build_qa/vertex-batch-1220/stats.log)与[前后比对](../../build_qa/vertex-batch-1220/comparison.log)。

全部 624 次移动中，超过 50 毫秒的从 336 次降到 0 次，超过 16.67 毫秒的从 445 次降到 201 次。全选汇总如下，单位为毫秒。

| 全选操作 | 样本数 | 原中位 / P95 | 新中位 / P95 | 新最大值 |
| --- | ---: | ---: | ---: | ---: |
| 按下含刷新 | 20 | 122.1 / 135.6 | 24.4 / 27.4 | 27.8 |
| 移动含刷新 | 240 | 265.7 / 299.1 | 17.6 / 25.2 | 41.5 |
| 绘制间隔 | 220 | 265.1 / 295.0 | 17.5 / 20.4 | 42.3 |
| 松开含刷新 | 20 | 187.4 / 223.1 | 118.6 / 127.0 | 136.5 |

单看事件处理，移动中位耗时从 137.1 降到 3.9 毫秒。完整校验移到松开时执行，使松开事件本身从 40.3 增到 72.7 毫秒。算上后续重画，松开总时间缩短，仍有约十分之一秒的停顿。

### 全选 34,904 个顶点

每格为优化前 → 优化后，单位毫秒。未注明 P95 的列为中位数。

| 缩放与输入视图 | 移动 | 移动 P95 | 绘制间隔 | 间隔 P95 | 按下 | 松开 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 100% 2D | 266.4 → 18.8 | 282.6 → 25.4 | 266.8 → 18.8 | 282.9 → 19.7 | 115.9 → 24.1 | 183.6 → 122.4 |
| 100% 3D | 269.2 → 17.0 | 299.1 → 25.2 | 264.7 → 16.9 | 300.3 → 25.2 | 122.7 → 25.0 | 183.7 → 109.1 |
| 125% 2D | 259.8 → 18.6 | 284.2 → 23.5 | 259.2 → 18.5 | 286.0 → 20.4 | 117.2 → 24.1 | 188.0 → 122.8 |
| 125% 3D | 257.3 → 17.6 | 272.9 → 24.7 | 256.9 → 17.6 | 271.9 → 25.2 | 124.0 → 27.6 | 183.3 → 110.8 |
| 150% 2D | 265.0 → 17.7 | 283.2 → 22.8 | 264.5 → 17.9 | 282.0 → 19.0 | 119.8 → 24.6 | 186.9 → 124.8 |
| 150% 3D | 260.2 → 17.5 | 270.3 → 28.3 | 259.4 → 17.4 | 270.6 → 27.0 | 120.6 → 26.7 | 190.1 → 112.2 |
| 175% 2D | 265.0 → 18.0 | 278.3 → 25.2 | 264.2 → 17.9 | 276.4 → 19.1 | 125.3 → 23.4 | 188.6 → 122.1 |
| 175% 3D | 263.2 → 16.6 | 277.7 → 23.7 | 262.6 → 16.5 | 279.8 → 24.6 | 125.3 → 24.9 | 188.2 → 108.8 |
| 200% 2D | 280.8 → 16.9 | 363.2 → 23.9 | 280.7 → 16.9 | 313.3 → 18.2 | 152.1 → 21.6 | 222.2 → 129.6 |
| 200% 3D | 282.4 → 16.1 | 309.5 → 23.2 | 280.0 → 16.1 | 322.3 → 23.7 | 132.3 → 24.3 | 208.5 → 110.4 |

### 不同规模下的移动

优化后中位数 / P95，单位毫秒。

| 顶点数 | 100% 2D | 100% 3D | 200% 2D | 200% 3D |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 7.6 / 15.9 | 6.8 / 13.0 | 7.2 / 15.4 | 6.1 / 14.9 |
| 512 | 7.7 / 16.9 | 7.5 / 15.0 | 6.9 / 14.1 | 6.0 / 13.5 |
| 2048 | 7.8 / 15.4 | 7.3 / 16.6 | 7.5 / 16.0 | 6.3 / 14.9 |
| 8192 | 10.9 / 17.4 | 10.1 / 18.2 | 10.7 / 15.6 | 9.6 / 18.5 |
| 34904 | 18.8 / 25.4 | 17.0 / 25.2 | 16.9 / 23.9 | 16.1 / 23.2 |

### 实测截图

视图极远时，大量相邻红点会连成色块。以下为各档全选最后一步，分辨单点需要放大。

- 100% [2D](../../build_qa/vertex-batch-1220/stress-1-67-2D.png) 和 [3D](../../build_qa/vertex-batch-1220/stress-1-67-3D.png)
- 125% [2D](../../build_qa/vertex-batch-1220/stress-1.25-67-2D.png) 和 [3D](../../build_qa/vertex-batch-1220/stress-1.25-67-3D.png)
- 150% [2D](../../build_qa/vertex-batch-1220/stress-1.5-67-2D.png) 和 [3D](../../build_qa/vertex-batch-1220/stress-1.5-67-3D.png)
- 175% [2D](../../build_qa/vertex-batch-1220/stress-1.75-67-2D.png) 和 [3D](../../build_qa/vertex-batch-1220/stress-1.75-67-3D.png)
- 200% [2D](../../build_qa/vertex-batch-1220/stress-2-67-2D.png) 和 [3D](../../build_qa/vertex-batch-1220/stress-2-67-3D.png)

### 未验证

计时反映 Qt 界面处理时间，没有测量物理鼠标到显示器的端到端延迟，也不能保证稳定 60 帧。未测试用户真实地图、其他显卡、任意曲面混合变形或长时间连续输入。未编译 BSP、启动游戏、打包或发布。

## 验证范围

- [相关 GoogleTest](../../build_qa/vertex-batch-1220/ui.log) 和 [XML](../../build_qa/vertex-batch-1220/ui.xml) 中 104 项通过，0 项失败，3 项按条件跳过，另有 5 项禁用。跳过项中的全图顶点压力和[固体拖动、微调、复制](../../build_qa/vertex-batch-1220/solid.log)已在提供合成网格后单独跑通，未使用外部岩壁地图。新增[重叠与批量回归](../../build_qa/vertex-batch-1220/added.log)也通过。
- 单独检查 [100%](../../build_qa/vertex-batch-1220/local-1.log) 和 [200%](../../build_qa/vertex-batch-1220/local-2.log) 下局部边移动、重合后再次拖动取消和撤销。两档结果内容一致。
- MAP 视口、F5 与 BSP 浏览的 Vulkan 相关用例通过，旧 OpenGL 选项未改变主视口渲染器。测试目录[未检出 OpenGL 模块](../../build_qa/vertex-batch-1220/modules.log)。[测试版启动检查](../../build_qa/vertex-batch-1220/smoke.log)退出码为 0。
- [全量构建](../../build_qa/vertex-batch-1220/third-build.log)和[最终增量构建](../../build_qa/vertex-batch-1220/final-build.log)成功。[测试程序（已清理）](refine-1224.md#archive-vertex-batch-1220)保留在独立工作区。

## 清理核验

按[本轮生成清单](../../build_qa/vertex-batch-1220/rebuildable.csv)逐项核对独立测试目录、文件长度、占用状态与路径，移除合成网格、编译中间文件、测试运行器、缓存和中间截图共 469 项，按文件长度合计 576,873,599 字节（550.15 MiB），清单剩余 0 项。保留正式测量日志、截图、数据与测试版运行依赖。[清理后启动检查](../../build_qa/vertex-batch-1220/smoke-clean.log)退出码 0，主程序哈希与清理前一致。原有工作区改动均保留。

## 复现命令

在 VS 2022 x64 开发者 PowerShell 的项目根目录使用独立测试目录。仅测试 MAP 编辑，不需要将地图编译成 BSP。

```powershell
$b = 'build_qa/vertex-batch-1220-repro'
New-Item -ItemType Directory "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/nologo /O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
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
            & "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective --gtest_repeat=2 *> $log
            $code = $LASTEXITCODE
            $match = (Select-String -Path $log -Pattern 'move-us ' | Select-Object -First 1).Line
            "$log code=$code $match"
            if ($code -ne 0) {Get-Content $log | Select-String "error:" | Select-Object -First 2}
        }
    }
}
Remove-Item Env:GAMS_VERTEX_STRESS,Env:GAMS_VERTEX_STRESS_IMAGE,Env:QT_SCALE_FACTOR -ErrorAction SilentlyContinue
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
