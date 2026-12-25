# 高 DPI 顶点编辑与重叠点显示

2026-12-20。基线为 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 和[本轮开始时的工作区](../../build_qa/vertex-dpi-1220/baseline.txt)，含上一轮顶点优化。47 个已修改、14 个未跟踪文件，暂存区为空。保留 [Windows x64 测试版（已清理）](refine-1224.md#archive-vertex-dpi-1220)。

## 复现与修改

两个高度不同的方块在顶视图中完全重叠。原版在五档缩放下均能复现选中的红点被盖住。[200% 原日志](../../build_qa/vertex-dpi-1220/before-2.log)中按下和松开都出现错误颜色，密集场景甚至找不到红色。[原图](../../build_qa/vertex-dpi-1220/before-2-picked.png)与[修复图](../../build_qa/vertex-dpi-1220/margin-2-picked.png)对比可见左下角的选中点。

- 四个视图在所有普通线和点之后画选中的边中点，再画选中的角点。保留深度拾取、组合键与撤销规则。
- [分项测量](../../build_qa/vertex-dpi-1220/probe.log)中，200% 下单独绘制 87,260 个已缓存的标记用了 40.25 ms，52,356 条线用了 21.93 ms。175% 之前逐个画矩形，开销更高。该测量只用来定位问题。
- 选中至少 128 个固体且未启用抗锯齿时，四档高 DPI 复用当前比例下的 Qt 标记轮廓，按行写入透明图层。按固体合并线段，跳过完全被自身标记遮住的短线。图层留边，最后合成时统一裁剪。[轮廓对照测试](../../build_qa/vertex-dpi-1220/margin-raster.log)检查每档 4,096 个位置、三种颜色、切回 125% 以及边界回退。

## 同场景实测

Windows x64、MSVC 2022、Qt 6.8.1、Ninja Release、GoogleTest 1.15.2、RTX 5070。程序回报 Vulkan。通过 QT_SCALE_FACTOR 调整缩放，请求窗口 1600 × 960，实际顶视图尺寸见表。两版分别在各档运行两轮，使用同样的 4,363 个合成方块、视点和步骤。表中单位为毫秒，箭头从本轮改动前指向改动后。点各档缩放可看新日志。[完整统计及图像对照](../../build_qa/vertex-dpi-1220/margin-summary.log)

| 缩放 | 顶视图逻辑尺寸 | 进入工具中位数 | 2D 缩放中位数 / P95 | 3D 转向中位数 / P95 | 框选松开到抓图中位数 |
| --- | --- | ---: | ---: | ---: | ---: |
| [100%](../../build_qa/vertex-dpi-1220/margin-1.log) | 500 × 332 | 62.4 → 63.1 | 5.18 / 19.09 → 4.89 / 18.86 | 6.90 / 8.08 → 6.29 / 8.10 | 20.7 → 21.7 |
| [125%](../../build_qa/vertex-dpi-1220/margin-1.25.log) | 469 × 275 | 283.5 → 100.2 | 14.72 / 66.26 → 3.96 / 16.91 | 47.99 / 51.05 → 11.62 / 13.85 | 95.8 → 27.3 |
| [150%](../../build_qa/vertex-dpi-1220/margin-1.5.log) | 341 × 204 | 299.5 → 105.9 | 15.27 / 63.37 → 4.21 / 17.55 | 54.74 / 59.57 → 9.39 / 10.13 | 91.4 → 25.4 |
| [175%](../../build_qa/vertex-dpi-1220/margin-1.75.log) | 249 × 172 | 917.3 → 104.8 | 36.83 / 223.21 → 3.59 / 17.11 | 215.48 / 218.92 → 9.38 / 9.77 | 231.8 → 25.5 |
| [200%](../../build_qa/vertex-dpi-1220/margin-2.log) | 181 × 172 | 287.7 → 111.4 | 11.37 / 67.29 → 2.78 / 17.49 | 52.66 / 59.65 → 8.78 / 9.20 | 92.5 → 26.0 |

每版每档缩放 48 次、转向 24 次，P95 取升序第 ⌈0.95 × N⌉ 项。单步放大 12 次再缩小 12 次。相机在 (-3600,-3100,490)，偏航 31–42°，俯仰 -18°，视角 85°。计时包括同步抓图，排除哈希计算。未选点时的总览、缩放和转向共 370 对图像哈希一致。选中后改用红色像素断言。进入工具计到首轮事件处理完成，框选从 (4,4) 到中心，这两项每档各 2 个样本，波动结论有限。

每档重复点选 40 次，计按下到松开，不含重绘。100%、125%、150%、175%、200% 的中位数 / P95 分别为 0.91 / 1.21 → 0.89 / 1.14，0.98 / 1.23 → 0.94 / 1.56，0.94 / 1.26 → 0.92 / 1.19，0.93 / 1.22 → 0.92 / 1.17，0.95 / 1.38 → 0.93 / 1.24。点选本身没有明显加速。200% 点选后的单次抓图中位数从 53.1 降到 18.2 ms，各 2 个样本。

以上未测物理显示帧间隔、真实地图、跨不同 DPI 显示器拖窗和其他缩放比例。没有启动游戏、HLDS 或真实地图编译，未打包发布。

## 操作与回归

- [重叠方块和密集场景](../../build_qa/vertex-dpi-1220/margin-2.log)在五档各跑两轮，含普通点选、Alt、Shift、Ctrl 取消和 Esc。检查角点、边中点在按下和松开时的颜色，并确认选择没有改写草稿。
- [四档小场景操作](../../build_qa/vertex-dpi-1220/ops-final-2.log)每档 4 项均通过。[首轮](../../build_qa/vertex-dpi-1220/ops-2.log)中小场景框选和点选覆盖同一组投影点，改为包含第二个方块。200% 下一格仅约 9 像素，小于 Qt 拖动阈值，测试先放大再走相同地图距离。保留原有坐标和断言。
- [首次打乱顺序](../../build_qa/vertex-dpi-1220/shuffle-2.log)时对接用例在 200% 失败，[单独复现](../../build_qa/vertex-dpi-1220/dock-alone.log)后[追踪选区](../../build_qa/vertex-dpi-1220/diagnose-2.log)发现框选起点落入窄条 5 像素拾取范围。测试起点与窄条横向至少相隔 6 像素，未更改拾取规则和对接断言。最终 [175%](../../build_qa/vertex-dpi-1220/shuffle-final-1.75.log)、[200%](../../build_qa/vertex-dpi-1220/shuffle-final-2.log) 各打乱两轮，每轮 12 项均通过。覆盖 3D 拖角、共边、非法拖动、取消、撤销、方向键微调和对接。打乱的是用例顺序，未随机生成鼠标轨迹。
- [界面回归](../../build_qa/vertex-dpi-1220/ui-final.log)及 [XML](../../build_qa/vertex-dpi-1220/ui-final.xml) 共 103 项，101 通过，2 项按条件跳过。其中[大选区拖动、微调及复制](../../build_qa/vertex-dpi-1220/stress.log)使用合成网格补跑通过，去重后通过 102 项。剩余一项是需要外部编译环境的 HINT 对照，另有 5 项原本禁用。MAP、F5、BSP 的 Vulkan 回归与旧 OpenGL 设置兼容检查通过，测试目录未发现 OpenGL 模块。[启动自检](../../build_qa/vertex-dpi-1220/smoke.log)退出码为 0。

## 复现命令

在 VS 2022 x64 开发者 PowerShell 项目根目录使用独立目录。前后对照保持同一密集场景测量流程。旧版预期在红点断言处失败，日志前缀为 `before`，改动后为 `margin`。

```powershell
$b = 'build_qa/vertex-dpi-1220-repro'
New-Item -ItemType Directory "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_VERTEX_GRID = "$pwd/$b/grid.map"
@'
import os
from tools.performance.brush_stress import box
with open(os.environ["GAMS_VERTEX_GRID"],"x") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4363):
        f.write("\n".join(box(i//66*208+i%66))+"\n")
    f.write("}\n")
'@ | python -B -
foreach ($scale in '1.25','1.5','1.75','2','1') {
    $env:QT_SCALE_FACTOR = $scale
    $env:GAMS_VERTEX_IMAGES = "$pwd/$b/margin-$scale"
    & "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.SelectedCornerAndMidpointStayAboveTheOtherBrushAtBothDepths:BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking" --gtest_repeat=2 *> "$b/margin-$scale.log"
}
$env:GAMS_VERTEX_GRID = $env:GAMS_VERTEX_IMAGES = $null
foreach ($scale in '1.25','1.5','1.75','2') {
    $env:QT_SCALE_FACTOR = $scale
    & "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.AppliedViewOptionsControlGridDragMarqueeAndVertexNudge:BrushReshape.PerspectiveHandlesCommitOneCornerDrag:BrushReshape.FourViewsClipVertexDragCancelAndF5Walk:BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking"
}
foreach ($scale in '1.75','2') {
    $env:QT_SCALE_FACTOR = $scale
    & "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*Vertex*:BrushSelection.SelectedCornerAndMidpoint*:BrushReshape.SingleCorner*:BrushReshape.IndexedVertex*:BrushReshape.SharedEdge*:BrushReshape.ViewBadgeEdge*:BrushReshape.PerspectiveHandles*:BrushReshape.FourViews*:VertexDock.OneClick*:VertexDock.OrderedPicks*" --gtest_shuffle --gtest_random_seed=1220 --gtest_repeat=2 *> "$b/shuffle-final-$scale.log"
    Get-Content "$b/shuffle-final-$scale.log" | Select-String "seed|error:|FAILED|PASSED" | Select-Object -First 15
}
$env:QT_SCALE_FACTOR = $null
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:BrushReshape.*:VertexDock.*:WireRasterTest.*:CommandBarGeometry.*:EditorLayoutTest.*Grid*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BspWorkspace.Vulkan*:BspTransfer.Vulkan*" "--gtest_output=xml:$b/ui-final.xml"
$env:GAMS_BRUSH_GRID = "$pwd/$b/grid.map"
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.StressGridDragNudgeAndDuplicate"
$env:GAMS_BRUSH_GRID = $null
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 清理核验

先保留报告、日志、对照截图和测试版，再按[本轮清单](../../build_qa/vertex-dpi-1220/rebuildable.csv)逐项核验文件路径、大小、链接和占用情况。删除 514 个可重建文件，含合成地图、重复抓图、临时测量程序、测试运行器及编译中间文件。按已删除文件长度合计 575,507,543 字节（548.85 MiB），清单残留 0 项。[清理后启动自检](../../build_qa/vertex-dpi-1220/smoke-clean.log)退出码为 0，程序 SHA-256 与清理前一致。Git 差异检查通过，暂存区为空。
