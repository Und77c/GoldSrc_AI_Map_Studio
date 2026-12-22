# 2D 与 3D 全图顶点松开鼠标压力测试

2026-12-20。起点为 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 和[本轮开始时的工作区](../../build_qa/vertex-release-1220/baseline.txt)，54 个已改文件、19 个未跟踪文件，暂存区为空。保留用户改动。仅使用合成 MAP 做编辑测试，未启动游戏、编译 BSP、打包或发布。

## 实测条件

- 对照[上一轮](vertex-batch-1220.md)的[完整数据](../../build_qa/vertex-batch-1220/stress.csv)。本轮先重建原测试版，对 100% 和 200% 的全选 2D、3D 各测两轮，再构建新版。复测和正式对照用相同合成文件，SHA-256 为 `4E288705876642F70A5202EC2CBAC7143EE7E9049F432084BEFF7C6817A40F57`。
- Windows x64，MSVC 2022、Qt 6.8.1、GoogleTest 1.15.2、Ninja Release，实窗请求 1600 × 960。四视图同时显示，3D 运行时报告 Vulkan 与 NVIDIA GeForce RTX 5070。66 列共 4,363 个方块，全部选中后有 34,904 个独立角点。
- 相机 (-3328,-4608,1792)，偏航 90°、俯仰 -45°、水平视角 90°。2D 顶视图按 Alt 选底角，3D 透视图直接拖动相同底角。相对起点向左移动 64、128、192、256、192、128、64、128、192、256、192、128 单位，再松开。
- 各档重复 2 轮，共 26 组、52 轮，624 次移动。每组有 2 个松开样本、24 个移动样本、22 个绘制间隔。全选档合并 5 档缩放和两个视图，20 个松开样本。另有 20 轮全选重复试验和 4 轮快速松开，均单独统计。
- 松开总耗时从派发 Qt 松开事件到一次界面事件处理结束，包括提交和四视图刷新。事件本身不包括后续绘制。P95 取升序第 ⌈0.95 × N⌉ 项。截图、校验、撤销均在计时外。正式样本关闭跟踪。

## 改动与验证

- `BrushReshape::commitVertexTranslation` 对至少 512 个且不少于世界固体总数八分之一的整批平移，复用原有顶点变形和贴图锁定规则。检查世界固体顺序、来源和选区后，按连续区段写入、解析和校验闭合性，按原顺序合并。全部通过才提交一次。场景刷新直接使用通过校验的网格。跨实体、世界固体不完整或局部变形等情况沿用常规流程。
- `MapViewport` 对全选框里的每一组角点直接比对，无法确认时仍使用距离查找。只在方块范围、投影、选区和最终位置吻合时复用 3D 红点层。2D 保留像素对齐的偏移。批量提交跳过临时空选区的界面更新和顶点工具用不到的普通线框预计算。
- 新增测试用同一草稿比较普通与分段提交的原始字节、网格、纹理和偏移。包括未移动的固体、块间注释、后续点实体、开启和关闭贴图锁定、过期场景、最后一项越界、撤销和重做。另测最后一段位移仅在松开事件到达的场景。
- 诊断样本[2D](../../build_qa/vertex-release-1220/second-2-67-2D.log)和[3D](../../build_qa/vertex-release-1220/second-2-67-3D.log)显示，200% 全选时写入和校验约 24 毫秒，随后同步刷新约 9–10 毫秒，其余时间包含视口绘制。这两次跟踪不计入正式统计。

## 正式对比

52 轮全部通过。[逐组数据与日志文件名](../../build_qa/vertex-release-1220/stress.csv)、[统计记录](../../build_qa/vertex-release-1220/stats.log)和[前后校验](../../build_qa/vertex-release-1220/comparison.log)保留在本轮独立目录。26 组最终 MAP 的 SHA-256 全部与上轮一致。拖动末步与松开后的红点中心、全部固体位置、只增加一次版本、再次拖动取消和逐字节撤销均通过。

全选五档合计，松开含刷新中位耗时从 118.6 降到 63.9 毫秒，降低约 46%。P95 从 127.0 降到 73.7 毫秒，最大值从 136.5 降到 77.8 毫秒。只看松开事件处理，中位数从 72.7 降至 33.2 毫秒。

| 移动顶点数 | 松开样本数 | 原中位数 / P95（毫秒） | 新中位数 / P95（毫秒） |
| ---: | ---: | ---: | ---: |
| 1 | 8 | 52.1 / 62.7 | 43.3 / 45.3 |
| 512 | 8 | 56.7 / 66.6 | 49.6 / 51.0 |
| 2,048 | 8 | 63.1 / 69.8 | 52.2 / 56.7 |
| 8,192 | 8 | 75.8 / 90.8 | 48.2 / 51.4 |
| 34,904 | 20 | 118.6 / 127.0 | 63.9 / 73.7 |

### 全选 34,904 个顶点

各格为上轮 → 本轮，单位毫秒。未注明 P95 的列均为中位数。每个视图和缩放组合只有两次松开，单档结果受波动影响。

| 缩放与视图 | 松开含刷新 | 松开事件 | 移动含刷新 | 移动 P95 | 绘制间隔 | 间隔 P95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 100% 2D | 122.4 → 58.5 | 72.9 → 31.9 | 18.8 → 17.7 | 25.4 → 23.0 | 18.8 → 17.8 | 19.7 → 19.0 |
| 100% 3D | 109.1 → 59.3 | 72.8 → 32.1 | 17.0 → 17.4 | 25.2 → 26.5 | 16.9 → 17.4 | 25.2 → 26.7 |
| 125% 2D | 122.8 → 72.2 | 72.1 → 32.0 | 18.6 → 18.3 | 23.5 → 27.6 | 18.5 → 18.5 | 20.4 → 19.6 |
| 125% 3D | 110.8 → 67.5 | 72.1 → 32.7 | 17.6 → 18.2 | 24.7 → 29.2 | 17.6 → 18.1 | 25.2 → 27.8 |
| 150% 2D | 124.8 → 73.4 | 73.8 → 33.6 | 17.7 → 18.2 | 22.8 → 25.7 | 17.9 → 18.1 | 19.0 → 19.4 |
| 150% 3D | 112.2 → 63.9 | 73.3 → 32.7 | 17.5 → 17.0 | 28.3 → 26.0 | 17.4 → 17.1 | 27.0 → 26.4 |
| 175% 2D | 122.1 → 73.6 | 72.8 → 34.6 | 18.0 → 17.6 | 25.2 → 24.6 | 17.9 → 17.6 | 19.1 → 18.9 |
| 175% 3D | 108.8 → 63.7 | 70.6 → 32.7 | 16.6 → 16.4 | 23.7 → 25.6 | 16.5 → 16.5 | 24.6 → 26.0 |
| 200% 2D | 129.6 → 59.9 | 75.9 → 33.4 | 16.9 → 17.0 | 23.9 → 24.2 | 16.9 → 17.1 | 18.2 → 18.2 |
| 200% 3D | 110.4 → 62.7 | 73.9 → 35.4 | 16.1 → 16.5 | 23.2 → 24.7 | 16.1 → 16.4 | 23.7 → 25.3 |

全选的连续移动中位耗时 17.6 → 17.5 毫秒，P95 为 25.2 → 25.6 毫秒。含所有负载的 624 步里，超过 16.67 毫秒的从 201 次增到 225 次，两轮都没有超过 50 毫秒的移动。未证实拖动流畅度进一步提高。

### 追加检查

- 重建优化前版本的 8 次全选松开中位数为 120.7 毫秒。新版在 100% 与 200% 两种缩放下各视图另跑 5 轮，共 20 轮，中位数 59.3 毫秒，P95 为 65.4 毫秒，最慢 66.4 毫秒。4 轮快速松开的第二次提交均正确。第二次操作只验证行为，未纳入计时。
- 10 张全选末步截图中 9 张与上轮文件哈希一致。[100% 2D 旧图](../../build_qa/vertex-batch-1220/stress-1-67-2D.png)和[新图](../../build_qa/vertex-release-1220/stress-1-67-2D.png)在顶部方块边框处有 [5 个像素差异](../../build_qa/vertex-release-1220/compare-image.log)，范围 x=129–130，y=28–30。锚点仍为红色。另见 200% [2D](../../build_qa/vertex-release-1220/stress-2-67-2D.png) 和 [3D](../../build_qa/vertex-release-1220/stress-2-67-3D.png)。
- 原始记录按本轮 [CSV](../../build_qa/vertex-release-1220/stress.csv) 所在目录查找。下表每个链接对应一份独立日志。

| 缩放和视图 | 本轮旧版复测 | 快速松开 | 新版追加全选 |
| --- | --- | --- | --- |
| 100% 2D | [2 轮](../../build_qa/vertex-release-1220/baseline-1-67-2D.log) | [1 轮](../../build_qa/vertex-release-1220/jump-1-67-2D.log) | [5 轮](../../build_qa/vertex-release-1220/repeat-1-67-2D.log) |
| 100% 3D | [2 轮](../../build_qa/vertex-release-1220/baseline-1-67-3D.log) | [1 轮](../../build_qa/vertex-release-1220/jump-1-67-3D.log) | [5 轮](../../build_qa/vertex-release-1220/repeat-1-67-3D.log) |
| 200% 2D | [2 轮](../../build_qa/vertex-release-1220/baseline-2-67-2D.log) | [1 轮](../../build_qa/vertex-release-1220/jump-2-67-2D.log) | [5 轮](../../build_qa/vertex-release-1220/repeat-2-67-2D.log) |
| 200% 3D | [2 轮](../../build_qa/vertex-release-1220/baseline-2-67-3D.log) | [1 轮](../../build_qa/vertex-release-1220/jump-2-67-3D.log) | [5 轮](../../build_qa/vertex-release-1220/repeat-2-67-3D.log) |

## 回归和范围

[相关回归](../../build_qa/vertex-release-1220/ui.log)及 [XML](../../build_qa/vertex-release-1220/ui.xml) 记录 105 项通过，0 项失败，3 项按条件跳过，另有 5 项禁用。跳过的两项网格测试已单独运行，包括上面的压力测试与[固体拖动、微调和复制](../../build_qa/vertex-release-1220/solid.log)。未使用外部岩壁对照图。额外核查局部边拖动、取消及撤销，[100%](../../build_qa/vertex-release-1220/local-1.log) 和 [200%](../../build_qa/vertex-release-1220/local-2.log) 都通过。

MAP、F5 和 BSP 浏览相关 Vulkan 测试通过，旧 OpenGL 设置未改变主视口渲染器。[测试目录模块检查](../../build_qa/vertex-release-1220/modules.log)未检出 OpenGL 模块。[初始构建](../../build_qa/vertex-release-1220/build.log)、[编辑器增量构建](../../build_qa/vertex-release-1220/second-build.log)、[测试增量构建](../../build_qa/vertex-release-1220/final-build.log)成功。[测试程序](../../build_qa/vertex-release-1220/gams.exe)的[启动检查](../../build_qa/vertex-release-1220/smoke.log)退出码 0。

仍可感到短暂停顿，尤其在非整数缩放下。以上为 Qt 实窗测试，不代表物理鼠标到屏幕的端到端延迟。未验证真实地图、其他显卡、大量跨实体混合变形或长时间操作。

## 清理

核对独立工作区的实际路径、目录链接、文件长度和占用情况后，按[本轮清单](../../build_qa/vertex-release-1220/rebuildable.csv)清理合成 MAP、测试运行器、编译中间文件、过程截图和缓存。共移除 476 项，按文件长度合计 577,525,497 字节（550.77 MiB），清单剩余 0 项。保留测试版及依赖、正式截图、日志和测量数据。[清理后启动检查](../../build_qa/vertex-release-1220/smoke-clean.log)退出码为 0，主程序 SHA-256 与清理前一致。

## 复现命令

在 VS 2022 x64 开发者 PowerShell 的项目根目录使用独立测试目录。仅测试 MAP 编辑，不需要将地图编译成 BSP。

```powershell
$b = 'build_qa/vertex-release-1220-repro'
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
            & "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective --gtest_repeat=2 *> $log
            $code = $LASTEXITCODE
            $match = (Select-String -Path $log -Pattern 'move-us ' | Select-Object -First 1).Line
            "$log code=$code $match"
            if ($code -ne 0) {Get-Content $log | Select-String "error:" | Select-Object -First 2}
        }
    }
}
foreach ($mode in 'repeat','jump') {
    $n = if ($mode -eq 'repeat') { 5 } else { 1 }
    if ($mode -eq 'jump') { $env:GAMS_VERTEX_RELEASE_JUMP = '1' }
    foreach ($scale in '2','1') {
        $env:QT_SCALE_FACTOR = $scale
        $env:GAMS_VERTEX_SIDE = '67'
        foreach ($view in '2D','3D') {
            $env:GAMS_VERTEX_VIEW = $view
            $env:GAMS_VERTEX_STRESS_IMAGE = "$pwd/$b/$mode-$scale-67-$view.png"
            & "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective "--gtest_repeat=$n" *> "$b/$mode-$scale-67-$view.log"
        }
    }
}
Remove-Item Env:GAMS_VERTEX_RELEASE_JUMP,Env:GAMS_VERTEX_STRESS,Env:GAMS_VERTEX_STRESS_IMAGE,Env:QT_SCALE_FACTOR -ErrorAction SilentlyContinue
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
