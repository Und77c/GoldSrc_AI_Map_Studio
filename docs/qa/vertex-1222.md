# 2026-12-22 顶点大选区、Vulkan 线框和 F3 详细记录

[启动测试版（已清理）](refine-1224.md#archive-vertex-1222) · [新记录目录](../../build_qa/vertex-1222/qa-traces) · [实测数据](../../build_qa/vertex-1222/results.txt) · [分析脚本](../../build_qa/vertex-1222/analyze.py)

## 怎么复测

使用测试版按 F3，勾选「详细记录（测试版）」并开始记录。用同一张地图和视点，切换线框，框选大部分固体，按 Shift+V，缩放三个二维视图，拖动几个顶点后逐次松开并撤销。保持连线和模型动画开启，先转动再停下五秒。卡住后点「标记卡顿」，等几秒再停止。取最新 JSONL，末行检查 summary 和 dropped。

本轮参考 [原始记录](../../build_qa/deep-1222/qa-traces/trace-20261222-094844-55d090a4.jsonl) 的选区规模和操作。原记录中有 27 次界面停顿，选中 17,441 / 17,452 个固体。旧记录只知连线开关状态，不能证明当时有多少线参与遮挡或固定视角下低帧率的主因。以下为合成实测，未载入原地图，未测实际工程的持续帧率。

## 本轮修改

1. 顶点工具下，部分选中的大场景可以分层绘制轮廓与静止手柄。拖动中跳过受影响的部分，另绘活动手柄。保留选区顺序和颜色。
2. 线框连线遮挡在同一相机、尺寸、可见条件、几何、材质和连线掩码下，第二次相同投影建立静态深度，随后复用。每个视口限一份，最多 4,194,304 像素。动画透明度不稳定时不用，模型、精灵继续更新。
3. 顶点松手先写入、校验并建立撤销记录。未裁剪的大场景在顺序和数量不变、改动不超过 32 个世界固体等条件下，从新文档重建改动项并更新摘要。无法确认一致时走原刷新路径。
4. Vulkan 线框核对旧、新索引及偏移。改动跨度不超过 32 个固体且布局兼容时仅上传对应顶点，扩大触及区块的可见性包围盒。结构变化时重建。扩大后的范围可能让后续剔除偏保守。
5. F3 串起输入、绘制、线框遮挡、模型姿态、上传原因、顶点命中、拖动预览及提交。具体字段见 [桌面说明](../../apps/desktop/README.md)。输入取同一视图下次绘制前最后一条已采样事件，计时到软件绘制完成。该数值受空闲及输入合并影响，不能当成设备到屏幕的延迟。子阶段有嵌套。

## 实测

基线为 56a1d5b 加已有工作区修改，[初始状态](../../build_qa/vertex-1222/base.txt) 与 [差异统计](../../build_qa/vertex-1222/diff.txt) 已保存。使用 MSVC 19.44、Qt 6.8.1、Release x64、RTX 5070、Vulkan、Qt 缩放 1。对照程序使用本轮改动前的桌面实现和同场景测量代码。交替跑三轮，同视点、顺序与窗口大小。下表为每版样本数，单位为毫秒。P95 取排序后第 ceil(0.95 × N) 个值。三次样本的 P95 就是最大值。

|操作|每版次数|原中位|新中位|原 P95|新 P95|
|---|---:|---:|---:|---:|---:|
|首次切线框及三维重绘|3|32.992|33.073|33.332|33.779|
|切回顶点工具并重绘四视图|12|168.397|67.233|174.125|70.397|
|二维单次滚轮及重绘|54|47.999|18.516|63.159|32.821|
|日志中的二维绘制|174|43.555|16.912|57.751|43.833|
|转动时主动三维绘制|192|7.307|7.188|8.211|8.227|
|转动并处理事件|192|9.270|9.044|11.012|11.802|
|连续转角的视口帧间隔|186|7.330|7.213|8.419|9.593|
|顶点点选|60|0.926|0.914|1.242|1.246|
|拖动一步含事件处理|36|7.524|7.390|13.552|13.655|
|松手事件|3|10.430|5.912|11.494|6.285|
|松手及后续事件处理|3|31.027|25.198|33.912|25.209|

前七行使用 1916 × 1040 窗口，17,452 个固体选 17,441 个，175 个点实体含 70 个模型，开动画、开连线、无限帧率、非直接呈现，开详细记录。只选世界固体时没有目标连线参与，另测混合选区。转角样本按日志筛选相邻偏航增量为 1 度且终点在 −7 至 7 度。后四行用 4,363 方块网格，关闭详细记录。21 组手柄掩码、拖动预览、提交内容及视图校验一致。未做整张真实地图逐像素对照。

每版各录到 18 次 ui_gap，中位 319.20 → 235.06，最大 901.10 → 378.19。脚本连续同步重绘及批量发送滚轮事件，中间没有逐条让出事件循环。该指标覆盖整批操作，不能与用户手动操作的次数直接比较。首次线框切换、点选与连续拖动改善未证实。转动帧间隔 P95 增加 1.17 毫秒，尚不能确定波动来源。缓存重绘没有折算成 FPS。

- 静态遮挡专项在新版内对同视点 64 条连线逐次清缓存再复用，16 对画面相同。整次绘制中位 16.349 → 1.571，P95 为 17.040 → 1.749。这是同版缓存对照。
- [混合选区](../../build_qa/vertex-1222/mixed.log) 有 263 帧记录 104 条目标连线，命中 112 帧。偏航 0 度的未命中 13 帧与命中 87 帧中，连线阶段中位 11.616 和 4.887，模型阶段 0.297 和 0.306。两组包含不同预热状态，仅供定位。
- [改动前失败用例](../../build_qa/vertex-1222/red.log) 的单固体线框上传 294,912 字节，修复后同一用例仅 480 字节，再次复用为 0。核对重新建场景、剔除、反向改动及结构变化。没有测出原地图 21 次重建中实际可替代几次。
- [拖动记录](../../build_qa/vertex-1222/traceDrag.log) 含 24 条输入关联绘制。一次 shape_commit 5.945，结果 local_world，其中写入及撤销 3.224，文档校验 2.553，安装场景 0.545。三轮前后对照、混合选区及拖动日志均有 summary，丢行 0，未见 error。
- [25 项专项](../../build_qa/vertex-1222/finalcheck.xml) 全通过，包含旧 OpenGL 设置下仍走 Vulkan、F3 跟随切页、阻塞落盘、遮挡、局部上传及三维拖动。[二维拖动](../../build_qa/vertex-1222/full2d.xml) 单独通过。[独立启动](../../build_qa/vertex-1222/smoke.log) 退出码 0。仅构建测试版，未全量回归、打包或发布。测试版 SHA256 为 `F4F19ACD6CC8757AC461F6B52ACC71AB283AB2E601019EB647BCDF8A32009DE4`。

## 本机复现

在 VS 2022 x64 开发者 PowerShell 从仓库根目录执行。下面以新的独立目录为例。原测试使用 build_qa/vertex-1222。构建和测量使用同一套本机依赖。

```powershell
$b='build_qa/vertex-1222-repeat'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:VSLANG=1033;$env:TEMP=$env:TMP="$pwd/$b/tmp";$env:Path="$pwd/.deps/bin;$env:Path";$env:QT_PLUGIN_PATH="$pwd/.deps/plugins";$env:QT_QPA_PLATFORM='windows';$env:QT_FORCE_STDERR_LOGGING='1';$env:QT_SCALE_FACTOR='1';
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON -DGAMS_QA_TRACE=ON
cmake --build $b -j 6 --target gams gams_ui_tests -- -k 0
$env:GAMS_VERTEX_GRID="$pwd/$b/tmp/grid.map"
@'
import os
from tools.performance.brush_stress import box
with open(os.environ["GAMS_VERTEX_GRID"],"x") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4363):
        f.write("\n".join(box(i//66*208+i%66))+"\n")
    f.write("}\n")
'@ | python -B -
$env:GAMS_VERTEX_GRID=$null
$env:GAMS_LINK_COMPARE='1'
$env:GAMS_VERTEX_STRESS="$pwd/$b/tmp/grid.map"
$env:GAMS_VERTEX_SIDE='67'
$env:GAMS_VERTEX_VIEW='3D'
& "$b/gams_ui_tests.exe" '--gtest_filter=VulkanPreview.LocalWireEdit*:VulkanPreview.WireLinks*:VulkanPreview.LargeIndexedWire*:QaTrace.*:EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording:VulkanPreview.StaticWireOcclusion*:VulkanPreview.WireAndTextured*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BrushSelection.DenseMixedMarquee*:BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking:BrushSelection.SelectedCornerAndMidpointStayAboveTheOtherBrushAtBothDepths:BrushSelection.FullMapVertexDragFromGridAndPerspective:BrushSelection.AppliedViewOptionsControlGridDragMarqueeAndVertexNudge:BrushSelection.PartialWorldAcceptsConsecutiveDragsAndUndoesEachRelease:*TargetLinksOnlyColorPixelsInFrontOfGeometry*'
$env:GAMS_VERTEX_VIEW='2D'
& "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective
$env:GAMS_LINK_COMPARE=$env:GAMS_VERTEX_STRESS=$env:GAMS_VERTEX_SIDE=$env:GAMS_VERTEX_VIEW=$null
$env:GAMS_MEASURE_DETAILED_TRACE='1'
$env:GAMS_WIRE_LINK_TIMING='partial'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording
$env:GAMS_LINK_MIXED='1'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording
$env:GAMS_LINK_MIXED=$env:GAMS_WIRE_LINK_TIMING=$null
$env:GAMS_VERTEX_GRID="$pwd/$b/tmp/grid.map"
$env:GAMS_VERTEX_DRAG='1'
& "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking
$env:GAMS_MEASURE_DETAILED_TRACE=$null
& "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking
$env:GAMS_VERTEX_DRAG=$null
& "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking
Start-Process -FilePath "$pwd/$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -PassThru -Wait
python -B build_qa/vertex-1222/analyze.py
```

复算使用原目录的 before 和 after 各三轮日志，含 drag 和 pick 变体。测试日志内原始 JSONL 路径按同名文件映射到 [保留证据](../../build_qa/vertex-1222/evidence)，用户新录制文件仍写入 qa-traces。中间构建时测试代码曾引用未定义的相机变量，修正后重新构建并完成上述专项。

## 交付检查

按[本轮清单](../../build_qa/vertex-1222/cleanup.csv)逐个删除 740 个编译中间文件、临时对照副本、合成网格和缓存。复查清单剩余 0 个，按已删除文件长度合计释放 621,554,886 字节，约 592.76 MiB。保留测试程序、运行依赖、专项测试、日志和 19 份自动记录。清理后再次独立启动成功，原始测量仍可复算。
