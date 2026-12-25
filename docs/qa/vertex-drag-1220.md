# 连续拖动顶点、松开和取消

2026-12-20。基线 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 加[原有工作区](../../build_qa/vertex-drag-1220/baseline.txt)，暂存区为空，47 个已改、16 个未跟踪文件，包含前两轮顶点优化。[Windows x64 测试版（已清理）](refine-1224.md#archive-vertex-drag-1220)

## 录屏与定位

QQ20261220-214653.mp4 长约 34.5 秒。约 6.9 秒顶视图能看到拉出的线，11.8 秒右侧显示已选 4,363 个固体、下方提示几何已更新，约 21 秒又可见伸出的线。视频可用于确定操作类型和选区规模，无法单凭画面确定输入事件与屏幕显示之间的延迟。没有读写原图或启动游戏。

[初测](../../build_qa/vertex-drag-1220/probe-1.log)中，100% 下鼠标移动事件本身约 3.6 ms，四视图处理到返回通常要 50 ms。原来每个步长都遍历大量无关固体的角点，重画各视图的静止标记和二维轮廓。松开时原本还会完整重读所有面。[原版断言](../../build_qa/vertex-drag-1220/before-sharing.log)证实编辑点之前未改的面列表也被重建。[新断言](../../build_qa/vertex-drag-1220/final-sharing.log)通过。

- BrushReshape 先依据原始坐标范围筛选，再按原有容差找共点并计算凸包。拖动时四个视图复用固定标记，二维视图复用固定轮廓，活动固体和 3D 表面继续实时更新。
- 视图变化后重建相应缓存。松开时核对未改固体的顺序、可见组和面数据。落在其他固体的顶点上时，下一次拖动前把新邻居也移出固定层。
- 对局部几何修改，MAP 解析器复核固体边界和完整字节，复用未变的面数据并修正后续区间。保留节点预算、诊断和整份文件摘要。单元测试还检查替换信息过期、截断和完整解析一致性。

## 测量

Windows x64、VS 2022、Qt 6.8.1、GoogleTest 1.15.2、Ninja Release，NVIDIA RTX 5070，窗口请求 1600 × 960，Windows 平台回报 Vulkan。使用 Qt 缩放因子，4,363 个合成方块，每行 66 个。全选后进入顶点工具，顶视图以中心放大 10 格。相机位于 (-3600,-3100,490)，偏航 37°、俯仰 -18°、视角 85°。Shift 按住第 2,212 个方块左下角投影处的两个端点，向左移动 12 步，每步 8 地图单位。这个步长便于重复测量，录屏显示的网格为 64。

每个比例每版 3 轮，拖动 36 个样本，松开 3 个样本。用 QElapsedTimer 测量事件派发及随后一次 processEvents，另记录单独事件耗时。按下及其首次绘制、摘要、额外抓图和撤销在计时外。P95 为升序第 ⌈0.95 × N⌉ 项。单位均为毫秒。表中箭头从本轮改动前指向最终版，单值仅测最终版。[统计](../../build_qa/vertex-drag-1220/final-stats.log)

| 缩放与新日志 | 顶视图逻辑尺寸 | 拖动中位数 | 拖动 P95 | 松开中位数 | 原日志 |
| --- | --- | ---: | ---: | ---: | --- |
| [100%](../../build_qa/vertex-drag-1220/final-1.log) | 500 × 332 | 50.71 → 7.99 | 72.54 → 17.24 | 102.75 → 43.02 | [原版](../../build_qa/vertex-drag-1220/before-1.log) |
| [125%](../../build_qa/vertex-drag-1220/final-1.25.log) | 469 × 275 | 8.91 | 30.94 | 45.39 | 未测 |
| [150%](../../build_qa/vertex-drag-1220/final-1.5.log) | 341 × 204 | 59.90 → 8.21 | 72.70 → 16.58 | 140.80 → 43.84 | [原版](../../build_qa/vertex-drag-1220/before-1.5.log) |
| [175%](../../build_qa/vertex-drag-1220/final-1.75.log) | 249 × 172 | 8.36 | 17.70 | 42.46 | 未测 |
| [200%](../../build_qa/vertex-drag-1220/final-2.log) | 181 × 172 | 59.26 → 7.27 | 80.67 → 16.66 | 140.99 → 42.06 | [原版](../../build_qa/vertex-drag-1220/before-2.log) |

200% 下，单独移动事件中位耗时 3.73 → 0.91，松开事件 36.69 → 18.46。加入拖动缓存后[中间版](../../build_qa/vertex-drag-1220/cached-2.log)松开仍约 124 ms，保留不变的网格后[另一轮](../../build_qa/vertex-drag-1220/reuse-2.log)约 85 ms。最终版允许已停止的重合邻居继续使用静止轮廓。五档均检查拖动期间版本不变、松开仅提交一次、再拖动后 Esc 取消、撤销后逐字节恢复。三档对照中第 6、12 步和提交后的顶视图共 27 对哈希一致，9 对 MAP 摘要一致。

## 回归与限制

- [MAP 与草稿](../../build_qa/vertex-drag-1220/unit.log) 30 项通过。[界面回归](../../build_qa/vertex-drag-1220/ui.log)及 [XML](../../build_qa/vertex-drag-1220/ui.xml) 148 项中 129 项通过，19 项按条件跳过。另用合成网格补跑[拖动与复制](../../build_qa/vertex-drag-1220/stress.log)，用 Qt 离屏环境补跑[隔离剪贴板](../../build_qa/vertex-drag-1220/clipboard.log)，均通过。两套去重共 161 项通过，17 项外部编译相关用例未执行，另有 5 项预先禁用。
- 追加检查重叠点、缩放、3D 拖角、四视图取消、微调和 F5。每档五项均通过，见 [100%](../../build_qa/vertex-drag-1220/ops-1.log)、[125%](../../build_qa/vertex-drag-1220/ops-1.25.log)、[150%](../../build_qa/vertex-drag-1220/ops-1.5.log)、[175%](../../build_qa/vertex-drag-1220/ops-1.75.log)、[200%](../../build_qa/vertex-drag-1220/ops-2.log)。旧 OpenGL 设置下 MAP 和 F5 仍使用 Vulkan，BSP Vulkan 回归通过。测试版目录未发现 OpenGL 模块。[启动自检](../../build_qa/vertex-drag-1220/smoke.log)退出码为 0。
- 尚未测用户真实地图、鼠标到屏幕的物理延迟、跨屏拖窗或同时移动数千个顶点。首次按下仍要准备缓存，125% 下拖动 P95 约 31 ms，松开仍有约 42–45 ms 的刷新。未打包发布。

## 复现

在 VS 2022 x64 开发者 PowerShell 的项目根目录运行。对照测量时保留相同的拖动与计时代码。第二次拖动取消放在全部计时之后。原版按 1、2、1.5 顺序采样，最终版追加 1.25 和 1.75。

```powershell
$b = 'build_qa/vertex-drag-1220-repro'
New-Item -ItemType Directory "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
cmake --build $b -j 5 --target gams_tests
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
$env:GAMS_LOAD_TRACE = $env:GAMS_VERTEX_DRAG = '1'
foreach ($scale in '1','2','1.5','1.25','1.75') {
    $env:QT_SCALE_FACTOR = $scale
    & "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking" --gtest_repeat=3 *> "$b/final-$scale.log"
}
$env:QT_SCALE_FACTOR = $env:GAMS_VERTEX_DRAG = $env:GAMS_LOAD_TRACE = $env:GAMS_VERTEX_GRID = $null
& "$b/gams_tests.exe" "--gtest_filter=MapDocument.*:MapDraft.*"
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:BrushReshape.*:VertexDock.*:WireRasterTest.*:CommandBarGeometry.*:EditorLayoutTest.*Grid*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:BrushCarve.*:BrushClipboard.*" "--gtest_output=xml:$b/ui.xml"
$env:GAMS_BRUSH_GRID = "$pwd/$b/grid.map"
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.StressGridDragNudgeAndDuplicate"
$env:GAMS_BRUSH_GRID = $null
$env:GAMS_VERTEX_GRID = "$pwd/$b/grid.map"
foreach ($scale in '1','1.25','1.5','1.75','2') {
    $env:QT_SCALE_FACTOR = $scale
    & "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.SelectedCornerAndMidpointStayAboveTheOtherBrushAtBothDepths:BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking:BrushReshape.PerspectiveHandlesCommitOneCornerDrag:BrushReshape.FourViewsClipVertexDragCancelAndF5Walk:BrushSelection.AppliedViewOptionsControlGridDragMarqueeAndVertexNudge"
}
$env:QT_SCALE_FACTOR = $env:GAMS_VERTEX_GRID = $null
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
$env:QT_QPA_PLATFORM = 'offscreen'
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushClipboard.MenuAndShortcutsPasteCancelCutDeleteUndoWholeGroup"
```

## 清理

保留报告、测量日志与当前测试版。按[本轮文件清单](../../build_qa/vertex-drag-1220/rebuildable.csv)检查路径、链接、大小及占用后，删除合成网格、测试运行器及编译中间文件共 491 个，按文件长度合计 616,187,538 字节（587.64 MiB），清单无残留。[清理后自检](../../build_qa/vertex-drag-1220/smoke-clean.log)退出码为 0，程序 SHA-256 与清理前一致。Git 差异检查通过，暂存区为空。
