# 2026-12-22 大地图线框、单选、顶点和光照预览

[测试程序（已清理）](refine-1224.md#archive-focus-1222) · [新日志目录](../../build_qa/focus-1222/qa-traces) · [实测汇总](../../build_qa/focus-1222/results.txt) · [复算脚本](../../build_qa/focus-1222/analyze.py)

## 复测顺序

打开测试版，按 F3，勾选「详细记录（测试版）」后开始。先开连线切线框，框选全部固体，保持视角不动五秒，转动后再停五秒。按 Shift+V，拖动同一个顶点并松手数次，撤销一次。取消全选，只选一个固体，再转动三维相机。最后依次切换传统光照、光追光照，再切回，等「正在准备光照」消失后观察画面。卡顿后点「标记卡顿」，最后停止。详细字段见 [桌面说明](../../apps/desktop/README.md)。

## 依据与修改

参考 [用户记录](../../build_qa/vertex-1222/qa-traces/trace-20261222-102610-a24bb96f.jsonl)。旧日志中 285 帧带 555 条连线，遮挡缓存命中 0 次，5 次提交全部完整刷新。单选时三张二维图重绘合计约 209 毫秒。实际记录缺少缓存拒绝原因，无法断定由哪个条件触发。以下实测只用合成数据。

1. 线框遮挡按投影和场景复用静态深度。旧逻辑遇到任一透明度会变化的固体就放弃整层缓存。现在单独处理这些固体及模型、精灵，转动时仍按完整投影计算。视口超过 4,194,304 像素或关闭大缓存等条件下仍可能不缓存。
2. 单选和小选区的顶点工具保留有序二维底图。移动相机时复用底图，场景、缩放或投影变化时重画。大型底图在重画时也可分层绘制。
3. 松手仍先完成文档校验和撤销写入。顺序、来源和总数匹配的完整场景支持局部刷新世界固体和实体固体，最多 256 个。重新从提交后的文档读取改动项并更新摘要。过滤、被裁剪或来源不明时保持完整刷新。
4. Vulkan 同布局仍只补写顶点。边数变化或改动分散时，使用静态线框缓冲区末尾的预留空间，最多 4,096 个顶点和 16,384 个索引。用原线段范围保持绘制顺序和高亮，扩大触及区块的剔除范围。最多保留 128 个重排固体，超出限制自动完整重建。预留区约 304 KiB，保守剔除有时会多提交不可见的线。
5. 大场景稳定预览使用草稿快照在后台准备光源和遮挡数据，安装前核对文档、修订、材质和视图模式。硬件队列仍在视口线程执行。准备期间显示临时着色画面。保留最近的两套光照数据，启用可见性筛选时将同尺寸小光照贴图按层提交。新增主线程、后台、采样与提交分项。两套数据会增加常驻内存，长期占用尚未量化。

## 验证条件

起点 56a1d5b，保留[原工作区状态](../../build_qa/focus-1222/base.txt)及[原差异统计](../../build_qa/focus-1222/diff.txt)。MSVC 2022 x64、Qt 6.8.1、Release、NVIDIA GeForce RTX 5070、Vulkan，Qt 缩放 1。独立 build_qa/focus-1222，启用详细记录，未启用视口对照构建。SHA256 为 `F99728B810E7B8108DF701D8283F9D00F5DC3170F979E403F91F3A4F499B99BB`。

## 合成实测

下表单位为毫秒，数值越小越好。每版三轮交替运行，P95 使用排序后第 ceil(0.95 × N) 项。仅三次的 P95 等于最大值。脚本分别统计第一次切入和回切，从 view_mode 事件计到对应帧绘制完成。首次响应包括过渡画面，完整光照以 ready 或有效复用帧为准。

|场景|每版样本|原中位|新中位|原 P95|新 P95|
|---|---:|---:|---:|---:|---:|
|单选，相机改变并重画三个二维视图|36|9.157|1.911|10.118|2.378|
|传统光照首次响应|3|189.612|1.490|193.744|1.591|
|传统光照首次完整显示|3|189.612|50.842|193.744|50.873|
|光追首次响应|3|88.829|11.520|125.064|12.313|
|光追首次完整显示|3|88.829|91.065|125.064|92.669|
|再次切入传统光照|3|52.319|24.214|54.101|24.592|
|再次切入光追|3|85.418|24.819|87.953|24.955|
|顶点点选|60|1.018|1.006|1.516|1.293|
|拖动一步含事件处理|36|7.809|7.681|14.256|13.823|
|松手事件|3|5.834|5.958|5.973|6.260|
|松手及后续事件处理|3|25.447|24.291|26.336|26.919|

- 使用 4,363 个方块，单选及光照场景额外放置 12 个光源。1600 × 960 窗口，相机按相同角度逐步转动。单选和光照打开详细记录，顶点拖动及点选测速关闭详细记录。单选的每轮 52 条二维记录里，底图命中由 0 增至 49。首次传统光照绘制调用从 11,411 减至 8,055，光追从 10,832 减至 8,362。48 组顶视图、预览、提交内容和选取结果校验相同。另有可见性、透明孔洞、光照贴图数组与逐张绘制的图像比较。
- 使用 [26,178 固体和 555 条连线](../../build_qa/focus-1222/linkfinal.log)，一个固体使用动画透明效果，671 × 368 视口，相机固定。每版 14 帧去掉前两帧，剩下 12 帧绘制中位 31.111 → 10.293，P95 为 34.034 → 10.684。每一帧与另一个清缓存渲染器画面一致。转动相机后确认不会沿用错误深度。这组对照只覆盖一种失效原因，不能直接预测原地图帧率。
- [混合选区测试](../../build_qa/focus-1222/mixedfinal.log) 中 264 帧各有 104 条连线。命中 113 帧，相机变化 81 帧，建缓存 69 帧，首次绘制 1 帧。F3 行能区分原因。[实体固体](../../build_qa/focus-1222/wallfinal.log)和[世界固体](../../build_qa/focus-1222/measureddrag.log)各改一个，记录显示 local_entities 和 local_world，分别用时 6.286 与 6.593。两例都核对改动、取消和撤销。
- [修复前复现](../../build_qa/focus-1222/red.log) 中单个固体改变边数导致重传 294,996 字节。修复后在 512 个固体中，改变边数、反复恢复及两个相距较远的改动均通过小于 4,096 字节且无整图重建的断言，静止复用上传 0 字节。与新建渲染器比较图像、关闭空间剔除时的线数，保留原剔除测试。
- [32 项专项](../../build_qa/focus-1222/finalcheck.xml)、[额外二维拖动](../../build_qa/focus-1222/full2d.xml)、[单选和光照](../../build_qa/focus-1222/first.xml)及独立启动通过。验证旧 OpenGL 设置下的地图视口、F5 仍使用 Vulkan，以及 F3 跨页、BSP 和阻塞记录。未运行完整回归，未改动真实地图，未打包或发布。
- 初期增量编译时，MSVC 中文头文件输出和路径分隔符差异导致旧对象与新结构混用，线框测试、F3 人工阻塞测试曾异常退出。校正依赖清单后强制重编全部 28 个受影响对象，再链接并验证。见[重编记录](../../build_qa/focus-1222/recompile.txt)和[最终构建](../../build_qa/focus-1222/validated.log)。测试夹具初版仍保持全选，调整为直接单选后，以日志 selected 等于 1 验证。
- 复算使用 base 和 now 三轮对照文件。网格和光照基线是更改对应路径之前的中间构建，已含线框修复。每轮旧网格测试唯一预期失败是旧实现缺少新增的 ready 标记。核对失败项后按切入模式的第一张完整光照帧计算。顶点和 555 条连线使用改动前的桌面实现。自动测试日志内 JSONL 路径按同名文件映射到 [保留证据](../../build_qa/focus-1222/evidence)。

## 限制与未验证

首次完整光追显示的中位数增加 2.236 毫秒，不能断言首次光追已提速。光追采样与硬件提交仍可能阻塞视口，切回更快。简单世界固体松手事件的中位数略升，点选和拖动未证实显著加速。新路径扩展了实体和变边数编辑的覆盖范围，未确认原记录里的 5 次编辑是否都适用。实际地图、长时间内存增长、帧率上限、快速连续切换时的所有组合尚未验证。

## 复现命令

在 VS 2022 x64 开发者 PowerShell，从项目根目录用新目录运行。旧版对照和新版原始记录可在原目录复算。以下命令用于重新构建和验证当前版本。

```powershell
$b='build_qa/focus-1222-repeat'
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
$lines=1..12|ForEach-Object {'{"classname" "light" "origin" "'+(-3300+$_*100)+' -2500 128" "_light" "255 250 235 400"}'}; Copy-Item -LiteralPath "$b/tmp/grid.map" -Destination "$b/tmp/lit.map";Add-Content "$b/tmp/lit.map" $lines -Encoding ascii;
$data=Get-Content -LiteralPath "$b/tmp/grid.map" -Raw
$data.Replace('"mapversion" "220"','"mapversion" "220"'+[Environment]::NewLine+'}'+[Environment]::NewLine+'{'+[Environment]::NewLine+'"classname" "func_wall"')|Set-Content "$b/tmp/owner.map" -Encoding ascii
$env:GAMS_VERTEX_STRESS="$pwd/$b/tmp/grid.map"
$env:GAMS_VERTEX_SIDE='67'
$env:GAMS_VERTEX_VIEW='3D'
$env:GAMS_LINK_COMPARE='1'
& "$b/gams_ui_tests.exe" '--gtest_filter=VulkanPreview.LocalWireEdit*:VulkanPreview.WireLinks*:VulkanPreview.LargeIndexedWire*:QaTrace.*:EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording:VulkanPreview.StaticWireOcclusion*:VulkanPreview.WireAndTextured*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BrushSelection.DenseMixedMarquee*:BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking:BrushSelection.SelectedCornerAndMidpointStayAboveTheOtherBrushAtBothDepths:BrushSelection.FullMapVertexDragFromGridAndPerspective:BrushSelection.AppliedViewOptionsControlGridDragMarqueeAndVertexNudge:BrushSelection.PartialWorldAcceptsConsecutiveDragsAndUndoesEachRelease:*TargetLinksOnlyColorPixelsInFrontOfGeometry*:VulkanPreview.AnimatedWireLinkDepth*:WalkEntities.VulkanPreviewLightArrays*:WalkEntities.VulkanLightingPreviews*:EditorLayoutTest.RayPreviewRequires*:EditorLayoutTest.IndependentRayPreview*:EditorLayoutTest.DisabledRayPreview*:*/BrushRendererTest.RayScenesShare*/Vulkan'
$env:GAMS_VERTEX_VIEW='2D'
& "$b/gams_ui_tests.exe" --gtest_filter=BrushSelection.FullMapVertexDragFromGridAndPerspective
$env:GAMS_VERTEX_VIEW=$env:GAMS_VERTEX_STRESS=$env:GAMS_VERTEX_SIDE=$env:GAMS_LINK_COMPARE=$null
$env:GAMS_MEASURE_DETAILED_TRACE='1'
$env:GAMS_LINK_MIXED='1'
$env:GAMS_WIRE_LINK_TIMING='partial'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording
$env:GAMS_WIRE_LINK_TIMING=$env:GAMS_LINK_MIXED=$null
$case='--gtest_filter=BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking'
$env:GAMS_VERTEX_DRAG='1'
$env:GAMS_VERTEX_GRID="$pwd/$b/tmp/owner.map"
$env:GAMS_VERTEX_OWNER='1'
& "$b/gams_ui_tests.exe" $case
$env:GAMS_VERTEX_OWNER=$null
$env:GAMS_VERTEX_GRID="$pwd/$b/tmp/lit.map"
$env:GAMS_FOCUS_SINGLE='1'
& "$b/gams_ui_tests.exe" $case
$env:GAMS_FOCUS_SINGLE=$null
$env:GAMS_VERTEX_GRID="$pwd/$b/tmp/grid.map"
& "$b/gams_ui_tests.exe" $case
$env:GAMS_MEASURE_DETAILED_TRACE=$null
& "$b/gams_ui_tests.exe" $case
$env:GAMS_VERTEX_DRAG=$null
& "$b/gams_ui_tests.exe" $case
Start-Process -FilePath "$pwd/$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -PassThru -Wait
python -B build_qa/focus-1222/analyze.py
```


## 交付检查

按[清理清单](../../build_qa/focus-1222/cleanup.csv)删除本轮临时对照程序、网格、编译中间件和缓存等 758 个文件。按文件长度合计释放 652,915,615 字节，约 622.67 MiB，清单剩余 0 个。保留 22 份自动测试记录、报告引用的日志、测试程序和依赖。清理后[独立启动](../../build_qa/focus-1222/smoke.log)退出码 0。报告链接和原测量复算均通过。
