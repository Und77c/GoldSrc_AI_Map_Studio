# 本机视口测试

## 2D 与 3D 全图顶点压力测试

`BrushSelection.FullMapVertexDragFromGridAndPerspective` 只在设置 `GAMS_VERTEX_STRESS` 后运行。它需要专用的 66 列、4,363 个方块的合成 MAP。全选固体并保持四视图打开，按 64 单位网格连续移动 12 步，松开后核对所有固体的范围和撤销结果。详见[样例生成命令和测量结果](../../docs/qa/vertex-stress-1220.md)。

`GAMS_VERTEX_VIEW` 选 `2D` 顶视图或 `3D` 透视图。`GAMS_VERTEX_SIDE` 设为 `0` 时只拖一个角点，设为 `8`、`16`、`32` 时框选相应边长的方块阵列，设为 `67` 时框选包括末尾不足一行的全部顶点。日志中 `move-us` 两列分别记录移动事件耗时和含界面刷新的总耗时，`paint-gap-us` 记录输入视图连续收到绘制事件的间隔，单位均为微秒。

拖动末步和松开后都检查鼠标所指的中心像素是否为红色。全图档另外从新位置再次拖动并按 Esc，核对草稿未变。抓图与取消检查都在计时外。`release-us` 记录松开事件及含界面刷新的总耗时。见[批量移动优化前后对比和复现命令](../../docs/qa/vertex-batch-1220.md)。

全选档设置 `GAMS_VERTEX_RELEASE_JUMP=1` 可额外检查快速松开。最后一段位移仅随松开事件传入，测试核对全部固体、红点以及两次撤销。设置 `GAMS_LOAD_TRACE=1` 可查看批量提交的 `write_us` 和 `refresh_us`。两者都不含后续绘制，完整耗时见 `release-us` 的第二列。见[松开耗时与复现命令](../../docs/qa/vertex-release-1220.md)。

全选松开专项测试中，设置 `GAMS_VERTEX_NO_GRAB=1` 可省去松开前的额外抓图，松开后仍检查红点。`GAMS_VERTEX_HOLD_MS` 可设置最后位置停留时间（0–1000 毫秒），该时间单独控制，不计入松开事件。`GAMS_VERTEX_DROP_IMAGE` 指定松开后的截图路径。`repaint-us` 记录松开后再次抓图耗时，`restart-us` 记录下一次按下并拖动第一步的总耗时，`jump-us` 记录松开事件携带新位置时的总耗时。见[松开分组与实测限制](../../docs/qa/vertex-drop-1220.md)。

## 动态模型和移动场景

复测偶发掉帧时，用 `GAMS_ANIMATED_CYCLES=120` 在同一进程记录 21,600 帧。先核对两版相同步号的画面摘要和工作量，再用步号对 180 取余，比较同一视点反复经过时的帧时。同步回读已包含在计时中。逐帧超时和连续 60 帧平均速度分开统计，详见[120 圈实测和命令](../../docs/qa/motion-120.md)。

运行 `ViewPerformance.VulkanAnimatedWorldRoute` 时，`GAMS_ANIMATED_CYCLES` 控制同一进程连续移动的圈数。未设置时仍跑原来的 180 步，保留原 CSV 列。设为 60 时，镜头每 180 步重复相同路线，动画时间继续前进，测试中途不换图或清空缓存。每步都回读画面并核对摘要，只在第一圈保存代表截图。多圈 CSV 增加命令记录、结束帧等待、贴图上传、纹理缓存和分组绘制计数。正式计时不打开跟踪日志。逐帧核对和复现命令见[最高负载长测](../../docs/qa/motion-endurance.md)。

评估[最高负载能否稳定在 60 FPS 以上](../../docs/qa/motion-60.md)时，用 `animated_world.py` 的 `--fleet` 选项，主测 `fleet16384.map`。每版按相同路线跑两轮，每轮 180 步。用总帧数除以总耗时，并统计 `ns * 60 > 1000000000` 的帧数、P95、最长帧及步号。每步对齐画面摘要、可见数、三角形和回读量。对照诊断轮的 `models` 与 `overlays` 可以区分模型和透明层绘制次数。

复测[动画模型索引与地形筛选](../../docs/qa/motion-indexed.md)时，逐步对齐 `hash`、`visible`、`triangles`、`world_bytes` 和 `read_bytes`。模型上传量 `model_bytes` 是观察指标，包含模型、实例和临时实体数据。对比时分开统计开了跟踪日志的诊断轮和正常计时轮。

使用 `python -B tools/performance/animated_world.py build_qa/fleet-repeat/input --fleet` 额外生成 `fleet8192.map` 与 `fleet16384.map`。每张共 16 列三节火车、16 部电梯、16 对重合闪烁面板、16 块动画箭头牌及一处动态水池。保留文件名，测试会检查相应数量。每轮给下述测试指定独立空目录。CSV 记录每帧时间、上传量、绘制次数和像素摘要，图像校验和截图在计时结束后进行。详见[对照结果和重跑方法](../../docs/qa/train-motion.md)。

使用已有的合成底图 `build_qa/round12/turbine` 和 `build_qa/round14/assets`。运行 `python -B tools/performance/animated_world.py build_qa/world-repeat/input`，目标必须是新目录。动态模型大图按实例数命名，`motion8192.map` 和 `motion16384.map` 另含水面、循环箭头、三节车厢、升降台和重叠闪烁面板。请勿编译到游戏目录。

实窗对照使用 `EditorLayoutTest.FixedCameraViewportBenchmark` 的 `GAMS_BENCH_MOTION_TIMING`。混合效果使用 `ViewPerformance.VulkanAnimatedWorldRoute`，设置 `GAMS_ANIMATED_WORLD` 为生成的 motion MAP，`GAMS_ANIMATED_OUTPUT` 为新建的空目录。此用例在测试中推进水纹和移动固体，保存逐帧耗时及截图。详见[测量条件与复测命令](../../docs/qa/mdl-motion.md)。

## 混合纹理与大量点实体

在项目根目录运行 `python tools/performance/texture_overlap.py build_qa/mixed-overlap/sample --mixed`，目标目录必须是新目录。保留 MAP、WAD 及 sprites 子目录。打开明暗纹理视图，启用特殊纹理透明、实体透明和过滤。分别在 (0, 0, 0) 和 (0, 1800, 0) 朝 +X 快速转头。两处都能看到两侧真实分层的透明板，中央共面区域应稳定显示蓝灰色普通墙面。

将 `GAMS_MIXED_OVERLAP_MAP` 设为生成的 MAP 绝对路径，执行 `gams_ui_tests.exe --gtest_also_run_disabled_tests --gtest_filter=VulkanMixedOverlap.*`。每行 `mixed` 后依次记录场景、帧号、渲染纳秒、点选纳秒、串色点数、命中固体号、叠加绘制次数、读回字节数。见[快转路线与回归](../../docs/qa/mixed-overlap.md)。

## 普通纹理与斜面

从项目根目录运行 `python tools/performance/texture_overlap.py build_qa/solid-overlap/sample --solid`，指定新目录。生成的 MAP 和 WAD 放在一起。地图内有 12,096 个固体，包含两组各 48 层的板。用纹理或明暗纹理视图，分别从 (0, 0, 0) 和 (0, 1152, 0) 朝 +X 转动，检查直墙和斜墙。测试不需要编译地图。

把 `GAMS_SOLID_OVERLAP_MAP` 设为该 MAP 的绝对路径，运行 `gams_ui_tests.exe --gtest_also_run_disabled_tests --gtest_filter=VulkanCoplanar.*`。日志每行 `solid` 后依次是场景、帧号、渲染纳秒、点选纳秒、串色点数、命中的固体号、三角形数和几何上传字节数。参见[大地图实测](../../docs/qa/solid-overlap.md)。

## 多层特殊纹理与精灵

在项目根目录执行 `python tools/performance/texture_overlap.py build_qa/overlap/sample`。输出目录必须是新目录。脚本生成 Valve 220 地图和八张合成纹理的 WAD，并复制项目里的测试精灵。一起保留三个文件。打开 `overlap.map`，使用明暗纹理视图，打开特殊纹理透明和过滤，在原点朝 +X 左右转头。第一对面部分重合，后面还有十层独立的面。

给 `GAMS_OVERLAP_MAP` 设置合成 MAP 的绝对路径，运行 `gams_ui_tests.exe --gtest_also_run_disabled_tests --gtest_filter=VulkanToolTransparency.DISABLED_LargeOverlapRoute`。每条 `route` 依次记录场景、帧号、渲染纳秒、中心点选纳秒、叠加绘制次数、读回字节数和中心颜色。四组场景只改内存副本。见[测试报告](../../docs/qa/texture-overlap.md)。

## 全选 105,880 个固体后连续拖动

用 `ViewPerformance.RidgeGestures`，设置 `GAMS_RIDGE=rush`、`GAMS_RIDGE_COMMIT=move`、`QT_FORCE_STDERR_LOGGING=1` 和 `GAMS_RIDGE_CHAIN=ms`。操作串中 `m` 表示平移，`s` 表示拉伸右侧手柄，长度至少两步时检查能否在提交中接收下一步。连续动作依次向右 18、向左 13 像素，循环使用这两个位移。测试检查手势光标、顶视图绘制、版本数、边界、固体数、遗漏数和逐步撤销，输出每一步 MAP 的 SHA-256。

可另设 `GAMS_RIDGE_SERIAL=1` 等待每一步提交，`GAMS_RIDGE_DELAY=825` 在后续按下前等 825 毫秒，或 `GAMS_RIDGE_UNDO=1` 在最后一步松手后立即撤销。切换实验前清除不用的环境变量。将同一操作串的 `ridge-chain hash` 逐步与等待版比对。计时含义及命令见[连续编辑实测](../../docs/performance/SELECTION_CHAIN.md)。

## 105,880 个固体快速移动

在原生 Windows 桌面运行 `gams_ui_tests.exe --gtest_filter=ViewPerformance.ShadedRush105880`。设 `GAMS_RUSH_CSV` 为项目 build_qa 下尚不存在的 CSV 路径，`GAMS_VIEW_TRACE=1`、`QT_FORCE_STDERR_LOGGING=1`。可用 `GAMS_RIDGE_COPY` 保留一份 MAP。默认生成带立柱的山体，设置 `GAMS_RUSH_ROCKS=1` 改用不规则岩石，`GAMS_RUSH_FOLLOW=1` 开启 2D 跟随，`GAMS_RUSH_START=1` 增加玩家出生点。未使用的开关请清除。

每种操作 64 步，保存输入到绘制耗时、相邻绘制开始间隔、固体上传字节和相机末帧 PNG。最后按住 W 两秒，记录 5,000 单位每秒下的绘制间隔。见[数据和复现方式](../../docs/performance/SHADED_RUSH.md)。

## 山体四视图

运行 `gams_ui_tests.exe --gtest_filter=ViewPerformance.RidgeGestures`。设 `GAMS_RIDGE=partial` 选择 1,840 个固体中的 460 个，`full` 全选同一张图，`large` 全选 35,880 个。测试只生成临时 MAP。要留一份可手动打开的合成图，给 `GAMS_RIDGE_COPY` 指定项目 build_qa 下尚不存在的文件名。每次运行前清除该变量或换一个新文件名。

设 `GAMS_RIDGE=rush-partial` 在上述 105,880 个固体山体图中选择左下角两块山体，共 460 个固体。`GAMS_RIDGE=rush` 选择整个地图。全选导航测试另设 `GAMS_VIEW_TRACE=1` 可检查线稿和加粗轮廓的两次绘制。全选提交测试另设 `GAMS_RIDGE_EARLY=1` 可在首轮事件处理后直接操作，跳过通常的 220 毫秒等待。

105,880 个固体的提交测试用 4 毫秒定时器采样界面响应。日志里的 `worst-gap` 是松手至提交的最大回调间隔，`settled-gap` 再覆盖提交后 350 毫秒。`ridge-map` 和 `ridge-final` 分别输出提交后的 MAP 和四窗格图像 SHA-256。另设 `GAMS_RIDGE_TURN=1` 和 `GAMS_LOAD_TRACE=1` 在松手后约 850 毫秒改变相机姿态，统计 `selection grid=` 行数和 `passes`。该实验要求此时仍在提交，并从日志核实确实发生第二轮渲染。见[实测记录](../../docs/performance/SELECTION_RELEASE.md)。

默认测每种操作 32 步，输出 `ridge-ms` 输入至绘制耗时、`ridge-gap` 连续重绘的开始间隔及 `ridge-image` 图像摘要。设 `QT_FORCE_STDERR_LOGGING=1` 保留 Qt 输出。另设 `GAMS_RIDGE_COMMIT=stretch` 或 `move` 单测松手返回、提交和一步撤销，设为 `cancel` 检查取消拉伸。回到导航测试前清除这个变量。详见[实测报告](../../docs/performance/RIDGE_GESTURES.md)。

## 复测 10 万固体从松手到画面更新完成的时间

使用同一张 `terrain_100000.map` 和同样的 Release 构建。每个场景独立启动三次 `gams_ui_tests.exe --gtest_filter=BrushSelection.StressGrid*`。先清空 `GAMS_BRUSH_ACTION`、`GAMS_BRUSH_HANDOFF`、`GAMS_BRUSH_RESUME`、`GAMS_LOAD_TRACE` 和 `GAMS_BRUSH_PIXELS`。Windows 原生窗口开启 `GAMS_BRUSH_NAVIGATION=1`，核对 Vulkan 和显卡名。单次看 `release`，紧接第二次拖动、滚轮和方向键时设 `GAMS_BRUSH_RESUME=on` 并看 `resumeAll`，连续移动时改为 `stream`。粘贴用下节的独立剪贴板步骤，核对 `actionDone`。每次切换场景前清理上个场景的变量。

诊断时单独开启 `GAMS_LOAD_TRACE=1`。同一视图可输出多条分块计时，2D、3D 和索引也会重叠，不能直接相加。用 `GAMS_BRUSH_PIXELS=1` 对照完整重绘，再加 `GAMS_BRUSH_LATE_VIEW=1` 测试更新途中调整视点和窗口大小。

[本机对照报告](../../docs/performance/SELECTION_SPEED.md) · [逐次记录](../../benchmarks/selection_terrain/speed_100k.csv)

## 复测全选移动后的粘贴、删除和另存为

沿用下方 100,000 固体示例。不要同时设置 `GAMS_BRUSH_HANDOFF` 或 `GAMS_BRUSH_RESUME`。在运行测试前选择一种 `GAMS_BRUSH_ACTION`，结束时清除。测试只操作合成 MAP，另存为目标由 `QTemporaryDir` 创建。保存测试用 Qt 文件对话框自动选择新路径。

- 原生 Windows + Vulkan 设置 `$env:GAMS_BRUSH_ACTION = "delete"` 或 `"save"`。另有 `deleteSave` 连续删除、保存，`deleteUndo` 在提交前撤回删除。
- 复制粘贴只在独立的 Qt 剪贴板测试。设置 `$env:QT_QPA_PLATFORM = "offscreen"`、`$env:GAMS_BRUSH_NAVIGATION = $null`、`$env:GAMS_BRUSH_ACTION = "paste"`，执行同一测试。用 `pasteSerial` 等待移动完成再粘贴，`pastePrior` 拖动前先复制，`pasteHold` 持续预览到移动完成，`pasteCancel` 取消预览，`pasteUndo` 在已点击放置后撤销，`pasteSave` 点击放置后立即另存为。运行完恢复原平台环境。
- 计时均从松手事件返回后开始。`copyReady`、`pasteReady`、`placeReturn` 是累计用时。`saveDialog` 是发现对话框的时刻，`saveFile` 是新文件出现的时刻，`actionDone` 还包括等待剩余后台工作。不要把失败操作的返回时间当成响应速度。

[压力对比、验证范围与数据](../../docs/performance/SELECTION_ACTIONS.md)

## 复测松手后换工具、框选和复制

在下方 10 万地形固体的 PowerShell 示例中，启动测试前设置 `$env:GAMS_BRUSH_HANDOFF = "on"`，在 `finally` 中清除该变量。和 `GAMS_BRUSH_RESUME` 分开跑，每次一个进程。可选模式如下。

- `on` 在第一次松手后立即按 Shift+B，用工具栏回到选择，框选左上区域再按上箭头。检查新选区位移和撤销重做。用 `serial` 测等待第一次完成后再执行相同操作。
- `box` 切到方块工具并画出预览，等移动完成后按 Esc，检查能单独取消预览。`idle` 在移动完成后切到方块工具，等待详细画面更新，再切回选择并比较顶视图像素。
- `copy` 仅在隔离环境中运行。用 `$env:QT_QPA_PLATFORM = "offscreen"` 和 `$env:GAMS_BRUSH_NAVIGATION = $null`，单独启动测试进程。检查 Ctrl+C 宣告格式、读取完整片段和每个固体原文。结束后恢复原平台设置。
- 跨批次测试单独设置 `$env:GAMS_BRUSH_RESUME = "retarget"`。连续拖四次、换选区再微调，校验第四次仍移动全图，第五步只移动新选区。

`handoff` 从第一次松手返回计至微调输入处理完，`handoffAll` 计至全部提交。分段计时 `boxSelect` 从框选移动后计起，`copyRead` 从复制命令返回后计起。见[同图对比和原始数据](../../docs/performance/SELECTION_HANDOFF.md)。

## 复测松手后立即拖动

在下文 10 万固体的 PowerShell 示例中，执行测试前设置 `$env:GAMS_BRUSH_RESUME = "on"`，并在 `finally` 中清除该变量。保留 `GAMS_BRUSH_NAVIGATION=1`。每次只运行一个测试窗口并保持前台焦点。测单次松手耗时时不设置 `GAMS_BRUSH_RESUME`。

- `on` 立即再拖，滚轮放大和缩回，按上箭头。检查三次独立编辑、逐面坐标、重画和撤销重做。
- `serial` 等第一次更新完成再拖，其余操作相同，便于对比旧版。
- `stream` 按住第二次拖动，间隔约 12 毫秒发送 72 次往返移动，分别记录事件处理时间和两次处理之间的间隔。
- `more` 连续拖动四次再微调。另有 `hold` 测第二次按住 1.8 秒，`cancel` 测 Esc，`invalid` 测第二次位移越界。
- `undo` 和 `inflight` 分别在微调还在排队和已经进入校验时发送 Ctrl+Z。

`resumeVisible` 从第一次松手后开始，计至第二次按下、移动并处理 Qt 事件，包含一次初始画面截取。结合后续像素和位移断言判断操作是否生效。`resumeAll` 计至两次拖动和一次微调全部完成。[压力测试对比](../../docs/performance/SELECTION_RESUME.md)

## 复现全选 41,472 或 100,000 个地形固体时的卡顿

`selection_terrain.py` 在 `build_qa/brush_stress` 新建 Valve 220 MAP，已有同名文件时拒绝覆盖。只引用仓库里的合成 GRID 纹理。此图只供编辑器压力测试，未封闭。用测试版打开后按「全图」，从顶视图空白处框住整片地形，确认选中数量与文件名相同。滚轮缩放，中键平移，左键从选区中间向右拖动，再试 3D 线框和带阴影纹理。

以下命令使用本轮 QA 构建目录。自动测试在内存中移动后撤销。普通方块网格的微调和复制回归保持原用法，运行时不要设置 `GAMS_BRUSH_NAVIGATION`。

```powershell
$bin = "$PWD/build_qa/terrain1218/bin"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_FORCE_STDERR_LOGGING = "1"
$count = 100000 # 也可以填 41472，省略生成器参数时默认 41472
$env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/terrain_$count.map"
if (!(Test-Path -LiteralPath $env:GAMS_BRUSH_GRID)) {
    python -B tools/performance/selection_terrain.py $count
}
$env:GAMS_BRUSH_NAVIGATION = "1"
try {
    & "$bin/gams_ui_tests.exe" '--gtest_filter=BrushSelection.StressGrid*'
} finally {
    $env:GAMS_BRUSH_NAVIGATION = $env:GAMS_BRUSH_GRID = $null
}
```

每种操作输出 `grid-ms` 计时，`grid-image` 记录静止画面的 SHA-256。可把 `GAMS_BRUSH_IMAGES` 设为已有的空测试目录来保存四幅 PNG，重复使用目录会更新同名截图。设置 `GAMS_BRUSH_PIXELS=1` 可以在松手后检查四个视图，并在首次转动后与重建的 Vulkan 视图对照。另加 `GAMS_BRUSH_LATE_VIEW=1` 可测后台重绘期间切换视角和调整窗口。详见[10 万固体的测试结果](../../docs/performance/SELECTION_100K.md)和[首轮 41,472 固体记录](../../docs/performance/SELECTION_TERRAIN.md)。

使用 [测试指南](../../docs/performance/PERFORMANCE_TEST_GUIDE.md) 设置原生 Qt 环境和独立的 build_qa 目录。脚本只处理已经准备好的测试副本。测试数据中不分发地图、贴图或模型。

- viewport.py 用独立进程运行 GoogleTest 的 FixedCameraViewportBenchmark。每轮保存逐帧纳秒 CSV、日志、固定图像、校验值和汇总。--trace 只在第 20 和第 800 次绘制记录诊断计数。--route 增加 3 段相机操作。每个开关均可传 0 或 1，包括 --largeCache、--batchTextures 和 --spatialCulling。
- compare_viewport.py 用 Pillow 比较相同机器、数据、尺寸和样本数的固定帧测试。包含各轮中位数、每个像素最大的 RGB 通道差、每组图片差异的最大像素数及点击摘要。same_image 只比较默认静态图的文件哈希。images 和 max_pixels_over8 包括全部附加路径图像。时间限定的测试样本数不同，单独看 results.json。
- lifecycle.py 用 psutil 读取子进程的工作集、私有字节和句柄。每个窗口先开 arte_drift，再替换为 1930te_v2，关闭窗口后记录一行。默认至少加载 20 张，--seconds 1800 运行至少半小时。--settled 在关窗后留给事件循环约 100 毫秒再采样。采样反映进程，不能直接判断某一类 Vulkan 对象是否泄漏。
- --exe 可传构建目录下的文件名或绝对路径。请使用没有用过的输出名。保持窗口可见、显示缩放与驱动相同，关闭不相干的图形负载。若程序返回非零，先检查当轮日志和已生成的部分结果。

## 第二轮原生 1080p

使用 100% 缩放的主显示器和 Windows Qt 平台插件。按测试指南设置 Qt DLL、插件路径并构建测试程序。测试用的 1930te_v2、arte_drift 和合成场景放在各自的 scenes/名称/名称.map，贴图和模型放在对应测试目录。--compose 只选择 Qt 窗口的合成方式，--api 选择 3D 后端。--native 会强制关闭节能和超采样并核验 GPU 输出尺寸。下例使用新标签，重复运行时更换标签。

```powershell
$r = "build_qa/vk-perf-r2"
python tools/performance/viewport.py $r newRun 1930te_v2 --native
python tools/performance/viewport.py $r traceRun 1930te_v2 --native --trace --repeat 1
python tools/performance/viewport.py $r forceRhi 1930te_v2 --native --compose 1
python tools/performance/lifecycle.py $r recreate --settled --check-handles
python tools/performance/lifecycle.py $r shared --reuse --settled --check-handles
```

同一窗口用 --reuse。否则每两次加载重新创建一个窗口。--check-handles 在安静的 Windows 进程预热后，断言第 20 次加载的句柄不超过第 6 次加 4。该阈值供本机诊断，不能自动推断资源类别。旧版本基线需要保存旧渲染逻辑、同样的原生尺寸测试入口和资源，且指定 --compose 1。只改 --compose 不会撤销标记优化。

## 两款编辑器的桌面对照

在独立 QA 桌面使用 pywin32、psutil、Pillow。先准备单独的 $r/JACK/jack.exe 及其本地配置和资源。不要使用安装目录、用户配置或指向它们的链接。配置参数、版本限制和场景说明见[结果](../../docs/performance/VULKAN_ROUND2.md)。每次仅开一个测试进程。脚本会移动鼠标，向测试窗口发送滚轮输入，并在 J.A.C.K. 前台使用 Shift+Z 最大化透视窗。测试期间让该窗口保持前台且无遮挡。仅在授权测试桌面采集，桌面变化文件包含 600×4 像素原始采样带，不要对外发送。

在项目根目录用 MSVC x64 开发者 PowerShell 编译独立 DXGI 观察程序。D3D11 仅用于桌面复制，不链接 GAMS。以下命令各跑一次，正式统计需要用独立标签重复三次。两端都以 120 Hz 重放，40 步后反向。每步按对应编辑器设置校准，修改滚轮速度后须重新校准。--gpu 另取一次进程 GPU 最忙引擎和专用内存计数，依赖 Windows 英文 PDH 计数器名称。

```powershell
Push-Location $r
cl.exe /nologo /std:c++20 /O2 /EHsc /D_CRT_SECURE_NO_WARNINGS ../../tools/performance/display_clock.cpp d3d11.lib dxgi.lib user32.lib dwmapi.lib
Pop-Location
python tools/performance/display_pair.py $r runJ jack --seconds 12 --warm 4
python tools/performance/display_pair.py $r runG gams --seconds 12 --warm 4
python tools/performance/compare_display.py "$r/sample.csv" "$r/runJ" "$r/runG"
```

compare_display.py 要求前台、尺寸、完成标记和 12 次单步响应均有效。请同时核对 skipped、输入发送偏差和静止帧。桌面变动率与实际显示器刷新、应用 Present 或内部重绘吞吐各有不同。

## 第三轮 Cinema

测试目录内准备 scenes/cj_1937_Cinema/cj_1937_Cinema.map 和同目录的 cj_1937_Cinema_generated.wad。在独立 J.A.C.K. 配置中给该目录设置 GameModdir 和对应 WAD。不要修改原图或安装版。r2.exe 是保留的第二轮测试程序。先按上文编译独立 display_clock.exe，设置 Qt 路径。以下各跑一次，正式比较需换新标签并重复三次。

```powershell
$r = "build_qa/vk-perf-r3"
python -B tools/performance/display_pair.py $r oldA gams --exe r2.exe --scene cj_1937_Cinema --seconds 12 --warm 4
python -B tools/performance/display_pair.py $r jackA jack --scene cj_1937_Cinema --seconds 12 --warm 4
python -B tools/performance/display_pair.py $r directA gams --scene cj_1937_Cinema --seconds 12 --warm 4 --direct 1
python -B tools/performance/compare_display.py "$r/table.csv" "$r/oldA" "$r/jackA" "$r/directA"
python -B tools/performance/lifecycle.py $r cycleA --direct --check-handles --settled
python -B tools/performance/lifecycle.py $r reuseA --direct --reuse --check-handles --settled
```

--direct 1 让桌面测试入口核实启动时的真实呈现状态、读回字节和后续绘制的回退次数。未传入该参数时使用常规窗口合成。--snapshots 在计时前保存 GAMS 的起点、前进 20 步和返回画面，仅用于单独的图像验证。--gpu 另测 PDH 计数器。比较程序还会输出同名 .singles.csv，包含每次单独输入的响应时间。lifecycle.py 的 --direct 同时把交替加载的第二张地图换为 Cinema，并检查确实使用直接呈现。详见[第三轮报告](../../docs/performance/VULKAN_ROUND3.md)。

## 第四轮 Cinema 连续移动

沿用上方独立 QA 场景、J.A.C.K. 副本和 display_clock.exe，第三轮保留原程序。第四轮程序另编到 build_qa/vk-perf-r4。先设置 Qt 路径。每次新建输出名，保持相同桌面环境。实际测试顺序见[第四轮报告](../../docs/performance/VULKAN_ROUND4.md)。

```powershell
$r = "$PWD/build_qa/vk-perf-r3"
$s = "$PWD/build_qa/vk-perf-r4"
$common = @("--scene","cj_1937_Cinema","--seconds","12","--warm","4")
python -B tools/performance/display_pair.py $r prior1 gams --direct 1 @common
python -B tools/performance/display_pair.py $r direct1 gams --direct 1 --exe "$s/gams_ui_tests.exe" @common
python -B tools/performance/display_pair.py $r jackTest1 jack @common
python -B tools/performance/compare_display.py "$s/replay.csv" "$r/prior1" "$r/direct1" "$r/jackTest1" --intervals
python -B tools/performance/test_display.py
python -B tools/performance/viewport.py $r previousView cj_1937_Cinema --native --direct 1 --repeat 2
python -B tools/performance/viewport.py $r currentView cj_1937_Cinema --native --direct 1 --repeat 2 --exe "$s/gams_ui_tests.exe"
python -B tools/performance/compare_viewport.py "$r/previousView" "$r/currentView" "$s/view.csv"
python -B tools/performance/lifecycle.py $r fourthCycles --direct --check-handles --settled --exe "$s/gams_ui_tests.exe"
python -B tools/performance/lifecycle.py $r fourthReuse --direct --reuse --check-handles --settled --exe "$s/gams_ui_tests.exe"
```

默认每轮 12 次孤立滚轮输入。另测时将公共参数改为 `--scene cj_1937_Cinema --seconds 4 --warm 2 --phase-sweep`。这会增加 6 秒，改发 36 次孤立输入，每组 12 次均匀错开一个 120 Hz 周期内的计划时刻，并在输出目录标记 phase-sweep。该模式单列分析。P95 取排好序的第 ⌈0.95n⌉ 个值。--intervals 另存 .intervals.csv，按进程分组后汇总，不能跨进程相减。--snapshots --gpu 仅用于两次额外的 GAMS 短测，使用 2 秒预热和 4 秒运动，不加 --phase-sweep。

如需复测刷新边界，按前文命令在第四轮目录重编 display_clock.exe，链接 dwmapi.lib。只在该测试子进程的环境里设置 GAMS_QA_REFRESH_LEAD_US 为 3500 或 5000。将以上测试的公共参数改成 `--scene cj_1937_Cinema --seconds 8 --warm 2 --meter "$s/display_clock.exe"`。该参数只改变时钟原点，使第一次计划输入接近预计刷新前指定的微秒数。实际提前量受发送误差和刷新漂移影响。常规测试不要设置该环境变量。分析工具的合成回归使用 `python -B tools/performance/test_display.py`。

motion_steps.py 用连续移动中的采样带哈希估算响应。同一程序和画面配置先选一轮前 80 步完整往返的记录作为校准。示例命令为 python -B tools/performance/motion_steps.py "$s/matched.csv" "$r/prior1" "$r/prior1" "$r/direct1"。J.A.C.K. 自行校准。只统计 40 毫秒内能唯一匹配的变化，结合匹配数量阅读，不能把未匹配输入当作响应时间为零。

## 第五轮 Cinema 刷新边界与换图

先按第四轮的说明准备 $r、$s、Qt、独立场景和桌面采样器。请在空闲的主屏上逐个运行。采集时不要覆盖窗口。下面是复测示例，每次使用新的标签。

```powershell
$t = "$PWD/build_qa/vk-perf-r5"
$names = @()
foreach ($lead in 3500,5000,2500) {
    $env:GAMS_QA_REFRESH_LEAD_US = "$lead"
    $opts = @("--scene","cj_1937_Cinema","--warm","4","--seconds","12","--meter","$s/display_clock.exe")
    python -B tools/performance/display_pair.py $r "old$lead" gams --direct 1 --exe "$s/gams_ui_tests.exe" @opts
    python -B tools/performance/display_pair.py $r "new$lead" gams --direct 1 --exe "$t/gams_ui_tests.exe" @opts
    python -B tools/performance/display_pair.py $r "jack$lead" jack @opts
    $names += @("$r/old$lead","$r/new$lead","$r/jack$lead")
}
Remove-Item Env:GAMS_QA_REFRESH_LEAD_US
python -B tools/performance/compare_display.py "$t/replay5.csv" @names --intervals
python -B tools/performance/pool_display.py "$t/replay5.csv" "$t/pooled.csv" --group old old2500 old3500 old5000 --group new new2500 new3500 new5000 --group jack jack2500 jack3500 jack5000
python -B tools/performance/test_display.py

$env:GAMS_VIEW_TRACE = "1"
$env:QT_FORCE_STDERR_LOGGING = "1"
$cycles = @("--direct","--settled","--loads","50","--check-handles","--exe","$t/gams_ui_tests.exe")
python -B tools/performance/lifecycle.py $r reuse50 --reuse @cycles
python -B tools/performance/lifecycle.py $r close50 @cycles
Remove-Item Env:GAMS_VIEW_TRACE,Env:QT_FORCE_STDERR_LOGGING
```

长测单独使用 4250 微秒、--warm 16 和 --seconds 60。不要与前三次合并。pool_display.py 的 --group 接受一个标签与该组运行名，输入需要同目录下的 .intervals.csv 与 .singles.csv。可直接用仓库中的 benchmarks/round5/motion.csv 复算，例如 --group r5final r5finalL2500 r5finalL3500 r5finalL5000。

按 120 Hz 重放的一个半输入周期定义长间隔，严格大于 12.5 毫秒。gaps_over_12_5 是总数，consecutive_gaps 是最长连续个数，peak_gaps_1s 按间隔结束时间计算任意一秒内的最多个数，左开右闭。每个进程重新计数。原有的 16.67 毫秒统计仍保留。1% Low 使用各程序全部间隔合并计算，按 viewport.py 的 metrics 约定传入纳秒，不平均每次运行的 Low。

--loads 接受不小于 20 的偶数。每对地图结束时采样，另设 --seconds 时必须同时满足轮数与时长。GAMS_VIEW_TRACE 会让测试输出 Cinema 视口纹理缓存的逻辑大小、数量和 Windows 堆回收耗时。该值无法代替进程内存或显存读数。GAMS_SOAK_HEAP 仅用于诊断，设置后在每对结束时强制额外回收一次，会干扰正常对照，正式测量时应移除该变量。旧版要测 50 次需同样加入生命周期计数及缓存日志。详见[本轮数据](../../docs/performance/VULKAN_ROUND5.md)。

## 第七轮 Cinema

沿用第六轮的 $r、$s 和 $u。新建 build_qa/vk-perf-r7，使用同一份已核验的测试资源和独立 J.A.C.K. 设置。用未占用的新标签复测，所有前台窗口测试串行运行。主表不启用计数器、逐帧计时或截图。

```powershell
$v = "$PWD/build_qa/vk-perf-r7"
$apps = @("base","new","jack")
foreach ($lead in 2500,3500,5000,4250,0) {
    if ($lead) { $env:GAMS_QA_REFRESH_LEAD_US = "$lead" } else { Remove-Item Env:GAMS_QA_REFRESH_LEAD_US -ErrorAction Ignore }
    $route = @("--seconds","12","--warm","4")
    if ($lead -eq 4250) { $route = @("--seconds","60","--warm","16") }
    if (!$lead) { $route = @("--seconds","4","--warm","2","--phase-sweep") }
    foreach ($who in $apps) {
        $kind = "gams"
        $opts = @("--direct","1","--exe","$v/gams_ui_tests.exe")
        if ($who -eq "base") { $opts[3] = "$u/gams_ui_tests.exe" }
        if ($who -eq "jack") { $kind = "jack"; $opts = @() }
        python -B tools/performance/display_pair.py $r "try7$who$lead" $kind --meter "$s/display_clock.exe" --scene cj_1937_Cinema @opts @route
    }
}
python -B tools/performance/display_pair.py $r try7stamp gams --scene cj_1937_Cinema --direct 1 --exe "$v/gams_ui_tests.exe" --meter "$s/display_clock.exe" --warm 2 --seconds 4 --phase-sweep --present-trace
python -B tools/performance/present_timing.py "$r/try7stamp" "$v/try7stamp.csv"
python -B tools/performance/pool_display.py benchmarks/round7/final.csv "$v/recheck.csv" --group r7base r7baseL2500 r7baseL3500 r7baseL5000 --group r7mixed r7mixedL2500 r7mixedL3500 r7mixedL5000 --group r7jack r7jackL2500 r7jackL3500 r7jackL5000
```

- 与前几轮相同，compare_display.py 加 --intervals 生成每个进程的逐次间隔与单步应答。每组先检查 launch.log 中的 GPU 尺寸、直接呈现与回退计数。诊断用 --present-trace 记录 QPC 时间和 CPU 取帧、录制、提交返回的耗时。present_timing.py 只拆分发送至画面变化之间有且只有一次提交返回的单步，其他样本保留空值。提交返回后仍包含 GPU、排队和桌面合成等时间。按本机时钟对齐的诊断不能单独归因给桌面合成器。
- 换图沿用第六轮 --ui-probe 命令，改为 --loads 20 和新版 --exe，另设 GAMS_LOAD_TRACE=1、QT_FORCE_STDERR_LOGGING=1，完成后移除。load 行包括同步打开接口中的准备、草稿与索引、发布耗时。worker 行的解析和网格构建已经计入准备时间，scene 行已计入发布。stages 行区分打开、挂载 WAD、模型根目录和定位、含固定等待的事件处理。应答探针仅表示系统消息是否能处理，用户输入在准备期间暂缓。
- [第七轮对照结果和限度](../../docs/performance/VULKAN_ROUND7.md)。

两次长测的复算命令如下。CSV 只含英文标记和数字。逐帧间隔先在各进程内部计算，合并时保留原进程名。复现两次错时滚轮时，给上方循环的 0 提前量组再跑一次，使用另一组未占用的标签。

```powershell
$data = "$PWD/benchmarks/round7"
foreach ($suffix in ".csv",".intervals.csv",".singles.csv") {
    $rows = @(Get-Content "$data/final60$suffix") + @(Get-Content "$data/second60$suffix" | Select-Object -Skip 1)
    $rows | Set-Content "$v/combined$suffix" -Encoding ascii
}
python -B tools/performance/pool_display.py "$v/combined.csv" "$v/verify60.csv" --group base r7longBase r7extraBase --group final r7mixedLong r7extraMixed --group jack r7longJack r7cleanJack
Get-FileHash "$v/verify60.csv","$data/both60.pooled.csv" | Select-Object -ExpandProperty Hash
```

## 第六轮 Cinema 复测

复用第五轮的场景、独立 J.A.C.K. 和桌面观察器。$t 指向第五轮，$u 指向第六轮。沿用三个初始提前量及 4250 微秒的长测。最终版标记为 r6ceil，r6final 和 r6drift 是定时器取整调整前保留的候选版。短测每个起始时刻各一次，长测每个程序一次。在第五轮命令中把 old 与 new 的可执行文件分别改为 "$t/gams_ui_tests.exe" 和 "$u/gams_ui_tests.exe"。错时输入单独设置 --warm 2 --seconds 4 --phase-sweep，移除 GAMS_QA_REFRESH_LEAD_US。注意验证真实窗口尺寸及是否有回退。

```powershell
$u = "$PWD/build_qa/vk-perf-r6"
$env:GAMS_VIEW_TRACE = "1"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:GAMS_SOAK_STATS = "1"
$env:GAMS_SOAK_IDLE = "1"
$cycle = @("--direct","--check-handles","--settled","--exe","$u/gams_ui_tests.exe")
python -B tools/performance/lifecycle.py $r sixReuse --loads 50 --reuse @cycle > "$u/sixReuse.log"
python -B tools/performance/lifecycle.py $r sixClose --loads 50 @cycle > "$u/sixClose.log"
python -B tools/performance/lifecycle.py $r sixProbe --loads 80 --reuse --ui-probe @cycle > "$u/sixProbe.log"
Remove-Item Env:GAMS_VIEW_TRACE,Env:QT_FORCE_STDERR_LOGGING,Env:GAMS_SOAK_STATS,Env:GAMS_SOAK_IDLE
python -B tools/performance/test_display.py
```

- GAMS_SOAK_STATS 记录 Windows 默认堆分配量及提交量、窗口对象树大小及顶层和子窗口个数。采样点在每对结束、处理延期删除之后，早于外部进程采样。GAMS_SOAK_IDLE 在同窗循环末尾额外等待 1.6 秒，输出一次内存记录。不要启用会主动改变堆的 GAMS_SOAK_HEAP。
- --ui-probe 需要 Windows、pywin32、--reuse 以及固定轮数。对测试进程最大的可见窗口每次应答后等待 5 毫秒再发送 WM_NULL。首次加载两张后启动，到最后一次加载结束为止。原始数据写入同名 .ui.csv。test_display.py 用模拟窗口验证探针只选本进程可见窗口并在句柄换主时中止。该探针包含读图、建网格、绘制、QTest 等待和调度时间，无法单独衡量堆锁或鼠标到屏幕的延迟。
- 复算主表可运行 `python -B tools/performance/pool_display.py benchmarks/round6/rounded.csv "$u/check.csv" --group r6old r6oldL2500 r6oldL3500 r6oldL5000 --group r6ceil r6ceilL2500 r6ceilL3500 r6ceilL5000 --group r6jack r6jackL2500 r6jackL3500 r6jackL5000`。其余数据见[第六轮报告](../../docs/performance/VULKAN_ROUND6.md)。

## 第八轮 Cinema 起步和加载分段

在空闲主屏按第七轮准备测试副本、桌面观察器和 Qt 路径。第七轮程序保留在 $v，第八轮在 $w。进入原生 1080p 视口时测试会移动鼠标，使用独立 J.A.C.K. 进程。以下每类输入分别运行，换未占用的标签再测一次长测与错时单步。

```powershell
$r = "$PWD/build_qa/vk-perf-r3"
$s = "$PWD/build_qa/vk-perf-r4"
$v = "$PWD/build_qa/vk-perf-r7"
$w = "$PWD/build_qa/vk-perf-r8"
$prefix = "check8"
foreach ($series in "long","phase","starts") {
    $route = @("--warm","16","--seconds","60")
    $env:GAMS_QA_REFRESH_LEAD_US = "4250"
    if ($series -eq "phase") {
        Remove-Item Env:GAMS_QA_REFRESH_LEAD_US
        $route = @("--warm","2","--seconds","4","--phase-sweep")
    }
    if ($series -eq "starts") { $route = @("--warm","4","--seconds","24","--restarts") }
    $runs = @()
    foreach ($who in "old","new","jack") {
        $kind = "gams"
        $opts = @("--direct","1","--exe","$v/gams_ui_tests.exe")
        if ($who -eq "new") { $opts[3] = "$w/gams_ui_tests.exe" }
        if ($who -eq "jack") { $kind = "jack"; $opts = @() }
        $tag = "$prefix$series$who"
        python -B tools/performance/display_pair.py $r $tag $kind --scene cj_1937_Cinema --meter "$s/display_clock.exe" @route @opts
        if ($LASTEXITCODE) { throw "采集失败 $tag" }
        $runs += "$r/$tag"
    }
    if ($series -eq "starts") {
        python -B tools/performance/compare_starts.py "$w/$prefix$series.csv" @runs
    } else {
        python -B tools/performance/compare_display.py "$w/$prefix$series.csv" @runs --intervals
    }
}
Remove-Item Env:GAMS_QA_REFRESH_LEAD_US -ErrorAction Ignore
python -B tools/performance/test_display.py
python -B tools/performance/pool_display.py benchmarks/round8/final60.csv "$w/recheck8.csv" --group base r8baseA r8baseB --group primed r8primedA r8primedB --group jack r8jackA r8jackB
```

- compare_display.py 的 first_change_ms 是第一条移动输入至首次有效画面变化。首秒从实际发送起算，只统计该秒内相邻变化的间隔。首个响应本身单列。检查 skipped 和 input_late_max_ms。
- --restarts 每两秒发送 160 步，随后静止约 2/3 秒，按 0、+1.75、+0.75、−0.75 毫秒循环错开计划起点。每轮两个完整往返，输入记录额外保存 planned_ms。compare_starts.py 检查序列、节奏和静止段，只输出每组第一秒。run_skipped 为整个进程运动阶段的采集漏样数，各行重复，不能求和。禁止把停顿计入连续运动 Low。
- 加载按第七轮 --ui-probe 的 20 次换图方法，同时设置 GAMS_LOAD_TRACE、GAMS_VIEW_TRACE、GAMS_SOAK_STATS、GAMS_SOAK_IDLE 和 QT_FORCE_STDERR_LOGGING 为 1。每条 stages 之前取最后一次 materials（显式挂载），后续首次大批几何 upload 和 kind 为 0 到 3 的首个 pane，依次为透视、顶、前、侧视图。pane 只输出达到 2 毫秒的绘制，缺项时需重新测量。projection 的 ready 表示开始取用时后台投影是否完成。载入计时和 --present-trace 均与主表独立。
- 诊断 GAMS 起步重画时，在 --restarts 后另加 --present-trace，单独运行。再用 python -B tools/performance/compare_starts.py 输出.csv 诊断目录 --grid-trace 统计首次输入后 80 毫秒内开始的各对相邻提交记录之间，平面视图达到 2 毫秒的绘制。若涉及多对，列出最早开始和最晚结束。时间相对首条实际输入，使用应用侧时钟。
- [本轮结果和局限](../../docs/performance/VULKAN_ROUND8.md)。

## 第九轮 Cinema 首帧和标记绘制

使用第八轮准备好的场景副本，保持相同的 Qt、Windows 主屏、Vulkan 原生直出设置。如下按每批 3 次运行，先第八轮再第九轮，随后倒序。输出目录必须未使用。只在单独的首帧测试中启用上传日志。

```powershell
$r = "$PWD/build_qa/vk-perf-r3"
$v = "$PWD/build_qa/vk-perf-r8"
$w = "$PWD/build_qa/vk-perf-r9"
$env:GAMS_LOAD_TRACE = "1"
$paths = @()
foreach ($tag in "baseView","newView","newMore","baseMore") {
    $exe = if ($tag.StartsWith("base")) { "$v/gams_ui_tests.exe" } else { "$w/gams_ui_tests.exe" }
    python -B tools/performance/viewport.py $r "check9$tag" cj_1937_Cinema --native --direct 1 --repeat 3 --trace --exe $exe
    if ($LASTEXITCODE) { throw "采集失败 $tag" }
    $paths += "$r/check9$tag"
}
Remove-Item Env:GAMS_LOAD_TRACE
python -B tools/performance/first_draw.py "$w/recheckFirst.csv" @paths
python -B tools/performance/compare_viewport.py $paths[0] $paths[1] "$w/recheckView.csv"
python -B tools/performance/compare_viewport.py $paths[3] $paths[2] "$w/recheckMore.csv"
python -B tools/performance/test_display.py
python -B tools/performance/pool_display.py benchmarks/round9/long.csv "$w/recheckPool.csv" --group r8 r8primedA r8primedB --group r9 r9newA r9newB --group jack r8jackA r8jackB
```

first_draw.py 在 open_ms 后取首次 upload，跳过示例房间的设备初始化。first_ms 为开始绘制到上传帧统计点的时间，pane_ms 为整个 3D 窗口的绘制时间。grids_ms 累加两者之前日志中不低于 2 毫秒的平面绘制。sample 列来自之后第一条定期帧统计，不能用作首帧数据。先核对场景哈希、分辨率、几何和纹理上传量、统计帧三角形数以及回读量，再比较耗时。

桌面长测、单步、起步测试沿用第八轮命令，把对照目录设为 vk-perf-r8，新目录设为 vk-perf-r9。两版附加的提交计时单独运行，在错时单步命令上增加 --present-trace，使用 present_timing.py 读取相应结果目录并另存 CSV。换图方法仍用第八轮的 20 次交替加载。参见[第九轮报告](../../docs/performance/VULKAN_ROUND9.md)。


## 第十轮 Cinema 起步和贴图上传

沿用第八轮的隔离目录、Qt 路径和独立桌面时钟。第九轮和第十轮构建目录分别为 build_qa/vk-perf-r9 和 build_qa/vk-perf-r10。应用内测试使用上一节的四批顺序。设置 GAMS_LOAD_TRACE=1，first_draw.py 读取第一条场景上传前的 record 行，导出纹理数、准备、贴图入队、缓冲区入队、开始绘制、绘制指令等耗时。staged 为 1 表示使用合并上传。缺少这些字段的旧日志保留空值。images_ms 是录制中的贴图准备时间，WAD 目录和解码合计另见 materials_ms。

主测保持原有的 4.25 毫秒名义提前量。单独诊断刷新边界时将它改为 1 毫秒。以下命令在空闲 QA 主屏串行执行，标签和输出文件不能复用。主表不要开 --present-trace。

```powershell
$r = "$PWD/build_qa/vk-perf-r3"
$s = "$PWD/build_qa/vk-perf-r4"
$w = "$PWD/build_qa/vk-perf-r10"
$opts = @("--scene","cj_1937_Cinema","--direct","1","--exe","$w/gams_ui_tests.exe","--meter","$s/display_clock.exe")
$env:GAMS_QA_REFRESH_LEAD_US = "1000"
python -B tools/performance/display_pair.py $r edge10 gams @opts --warm 2 --seconds 6 --present-trace
python -B tools/performance/compare_display.py "$w/edge10.csv" "$r/edge10" --intervals
$env:GAMS_QA_REFRESH_LEAD_US = "4250"
python -B tools/performance/display_pair.py $r start10 gams @opts --warm 4 --seconds 24 --restarts
python -B tools/performance/compare_starts.py "$w/start10.csv" "$r/start10"
foreach ($tag in @("long10A","long10B")) {
    python -B tools/performance/display_pair.py $r $tag gams @opts --warm 16 --seconds 60
}
Remove-Item Env:GAMS_QA_REFRESH_LEAD_US
foreach ($tag in @("phase10A","phase10B")) {
    python -B tools/performance/display_pair.py $r $tag gams @opts --warm 2 --seconds 4 --phase-sweep
}
python -B tools/performance/compare_display.py "$w/long10.csv" "$r/long10A" "$r/long10B" --intervals
python -B tools/performance/pool_display.py "$w/long10.csv" "$w/pooled10.csv" --group r10 long10A long10B
python -B tools/performance/pool_display.py benchmarks/round10/long.csv "$w/recheck10.csv" --group r9 r9newA r9newB --group trial r10newA r10newB --group r10 r10finalA r10finalB --group jack r8jackA r8jackB
```

使用 pace 行的 qpc 减 clock.txt 原点，取 750 毫秒至运动结束之前的记录。interval、period、remaining、cost 以毫秒计，分别是相邻输入间隔、刷新周期、预计刷新余量和近期绘制中位数。ticks 是定时器请求值，实际执行时刻还受系统调度影响。第十轮的 trial 是最后一毫秒修正前的候选版，须与最终版分组。详情见[第十轮实测](../../docs/performance/VULKAN_ROUND10.md)。

## 第十一轮棱镜水道

详见[复测说明](../../benchmarks/round11/README.md)。合成 MAP 原件保存在 build_qa/prism-lagoon-1216/turbine。独立目录 build_qa/round11 使用同内容副本和隔离的 J.A.C.K. 配置。运行测试前确认 1080p、120 Hz 且桌面空闲。replay.py 使用独立进程核对前台、窗口原点、客户区尺寸和计时原点。固定视点测试入口新增 GAMS_BENCH_ANIM 和 GAMS_BENCH_MODE。Vulkan 与 OpenGL 在 GAMS_VIEW_TRACE 日志中分别记录当次渲染器、画面尺寸、style、lines、triangles 和传输字节。

按 [analyze.py](../../benchmarks/round11/analyze.py) 汇总 DXGI 采样。有效更新数保留 120 像素、通道差至少 5 的阈值。raw_hash_changes 只数相邻采样带哈希不同的次数，便于识别低纹理区域的漏计。独立运行之间不拼接帧间隔。NVIDIA 浮层在预热移动阶段另行取样，无法辨读或未识别应用时写 N/A。
