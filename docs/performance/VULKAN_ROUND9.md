# 第九轮 · Cinema 首帧与点实体

2026-12-16，基线为 da5581d 加第八轮结束时的工作区。开始时 65 个受跟踪文件有修改，另有未跟踪的源码和报告，暂存区为空。保留第八轮程序和数据，使用 MSVC 2022 x64、Qt 6.8.1、C++20、Ninja 和 Release 配置，GAMS_VIEWPORT_LAB=OFF。只构建 build_qa/vk-perf-r9 测试版，未打包。

**结论**　Cinema 原生 1080p 的首次 3D 绘制从 83.49 降到 69.71 毫秒，应用内旋转重绘吞吐提高 14.7%。两轮桌面长测的 Low 基本持平，反复起步的慢间隔没有减少。固定节奏单步快了 0.23 毫秒，两批错时单步合计每版 144 次，中位数慢了 0.16 毫秒。尚无稳定缩小与 J.A.C.K. 单步差距的证据。

## 实测条件

- 同一台 Windows 主屏、RTX 5070、1920×1080 原生 Vulkan 直出，系统报告 119 Hz，按 120 Hz 发送移动输入。关闭限帧、节能、超采样和动画，保持贴图过滤。无桌面配置或刷新率改动。程序中直接呈现仍需在 3D 性能设置中开启。
- 继续使用 cj_1937_Cinema.map 及其 WAD 的独立副本。沿用[第八轮](VULKAN_ROUND8.md)的文件哈希、取景方式和桌面采样带。5310 个笔刷、32218 个面、65152 个三角形、425 个点实体和 247 种贴图。原有 272 个省略网格和 NULL 贴图提示仍在。
- 应用内实验由两版程序重新运行，自动取景。桌面长测、起步和错时单步重跑第九轮，第八轮和 J.A.C.K. 的对照使用刚完成的上一轮原始记录重新统计。J.A.C.K. 第二组长测有 1 次 DXGI 合并采样。未校准物理鼠标和面板显示延迟，未验证 J.A.C.K. 内部轨迹、提交顺序和渲染细节相同。

## 改动和验证

1. [贴图检查](../../apps/desktop/brush_backend.h)原来每个像素都判断一次透明度。现在先确认第一个像素不透明，逐行累积每个像素与首像素有哪些字节不同。若透明度字节有任何差异，立即放弃生成多级纹理。整张图同色也不生成。没有改动 WAD 像素、过滤方式或上传格式。
2. [静态笔刷](../../apps/desktop/walk_gpu.cpp)检查预算时已算出三角形所需的顶点数。直接用它预留空间，减少上传前的扩容和复制。保留静态上限、动态纹理回退及上传后释放临时顶点的行为。此项与贴图检查一同测量，单项节省时间未分离。
3. [点实体绘制](../../apps/desktop/brush_gpu_data.h)显式标记普通立方体与方向标记。Vulkan 无需编号图时，仅合并视图矩阵和高亮一致且顶点连续的相邻标记。保持原顺序，不跨模型合并。点选时仍逐一输出编号。合成五点场景先复现三组均为 5 次绘制，修改后未选中为 1 次，选中中间实体为 3 次，取消选中回到 1 次。请求编号图时仍为 5 次且全部编号可读，颜色图一致。

**合成计时**　[4096×2758 不透明图](../../benchmarks/round9/mip.csv)仅末像素颜色不同，12 次扫描的中位数从 15.41 降至 1.63 毫秒。另测两种 32 位布局、含行填充、奇数宽、纯色和首中尾透明像素。合成扫描耗时不能直接相加到实图收益中。

**独立计时诊断**　开启提交日志，按输入和桌面变化之间唯一一次 Vulkan 提交返回配对。[第八轮](../../benchmarks/round9/baseTrace.csv)与[第九轮](../../benchmarks/round9/newTrace.csv)各 36 个错时单步，可唯一匹配 34 和 35 个。输入到提交返回中位数分别为 2.05 和 2.04 毫秒，返回至桌面变化约 5.24 和 5.40 毫秒。完整 36 次中位数为 7.08 和 7.07 毫秒。不能把提交返回后的时间全部归于 DWM。日志会影响计时，主表另测。


## 原生 1080p 首次绘制

[首帧分段](../../benchmarks/round9/first.csv)每版 6 次独立启动。每批 3 次，依次运行第八轮、第九轮、第九轮、第八轮。表内时间为中位数，单位为毫秒。先显示示例房间，打开 Cinema，挂载测试资源并自动取景。从 open_ms 后第一条场景上传记录读取计时，排除启动示例房间时的初始化。并未清空系统文件或驱动缓存。

|阶段|第八轮|第九轮|
|---|---:|---:|
|openMap|99.84|99.22|
|显式挂载 WAD 的目录和贴图处理|21.35|21.45|
|6 次平面窗口绘制合计|51.54|51.45|
|3D 首帧到上传统计点|83.49|69.71|
|其中 Vulkan 录制|38.06|39.65|
|其中提交收尾|7.93|7.92|
|3D 首帧所在窗口绘制|83.54|69.76|
|平面与首次 3D 窗口绘制合计|134.97|121.43|

首帧到上传统计点的耗时下降 **16.5%**，两版范围为 82.85～84.52 和 67.02～73.07 毫秒。每次上传几何 11727360 字节、纹理 45181952 字节。逐次扣除录制与收尾后，其余时间的中位数从 37.47 降至 22.53 毫秒。改善主要发生在首帧准备阶段，录制略慢，WAD 文件处理没有明显变化。绘制合计按每次运行先求和再取中位数，未计入其他事件或等待时间，无法等同打开文件到用户看到画面的耗时。

## 应用内重绘与点选

每进程固定视角 720 次、旋转 240 次、点选 100 次。分别计算各进程 P50 和 P95 后再取 6 次的中位数。单位为毫秒。

|[应用内对照](../../benchmarks/round9/internal.csv)|第八轮 P50 / P95|第九轮 P50 / P95|
|---|---:|---:|
|固定重绘|0.773 / 1.005|0.678 / 0.887|
|旋转重绘|0.783 / 1.027|0.687 / 0.899|
|点选|0.446 / 0.542|0.450 / 0.547|

旋转时每秒可完成的应用内重绘从 1218.94 提高到 1398.30，约增加 14.7%。点选时间略升。各进程首条定期帧统计均为 67704 个三角形、0 字节回读。绘制调用从 941 降至 534，其中点标记和模型从 416 降到 9。该取景下可见模型实例始终为 1。应用内吞吐无法换算为实际屏幕刷新率。

[前半组](../../benchmarks/round9/view.csv)与[后半组](../../benchmarks/round9/viewMore.csv)应用内截图逐像素相同，点选摘要一致。[桌面截图](../../benchmarks/round9/pixels.csv)起点、前进与返回三个位置各有 55467、54575、56901 个像素出现差异，单通道最大差值为 1/255。未发现大范围可见内容消失，其他地图和特殊材质仍未验证。

## 反复起步

[每版各 12 次](../../benchmarks/round9/starts.csv)，预热 4 秒，回放 24 秒。每 2 秒内输入 160 步再休息约 2/3 秒。名义提前量按 4.25、2.5、3.5、5 毫秒轮换。每次首秒从首次实际输入算起。静止段不计入相邻画面的间隔。

|指标|第八轮|第九轮|J.A.C.K.|
|---|---:|---:|---:|
|首次变化中位数，毫秒|5.86|5.71|4.62|
|首秒最长间隔，毫秒|16.82|16.76|14.34|
|首秒超过 12.5 毫秒的间隔数|4|4|1|
|最长连续慢间隔数|1|1|1|
|输入最大发送延后，毫秒|2.44|1.21|1.20|

**实测与估算**　逐次检查[起步后 60 毫秒](../../benchmarks/round9/early.csv)内桌面采样带的变化。第九轮第 1、2、3、6 次都在首幅到第二幅变化之间隔了 16.63 至 16.76 毫秒。用第四轮 r4prevB 的前向画面哈希估算，第二幅都对应输入的第 2 步，延迟约 10.97 至 12.96 毫秒。没有跳过该步的迹象。采样带变化时间为实测，具体步号来自画面匹配。第八轮有 3 次在第二幅前、1 次在第三幅前。本轮未修改刷新定时策略，尚未消除由即时起步过渡到连续刷新时的偶发停顿。没有同时采到每步的 GPU 完成时刻，无法单独确定桌面合成器占用的时间。

## 桌面长测和单次操作

[逐进程数据](../../benchmarks/round9/long.csv)每版两个独立进程，各预热 16 秒、运动 60 秒、7200 步，名义起始提前量 4.25 毫秒。第九轮运动输入最大发送延后 1.33 毫秒以内，DXGI 未报告漏样。[直出检查](../../benchmarks/round9/long.presentation.csv)共 18455 次，回退 0 次。使用桌面 600×4 像素的采样带，至少 120 像素有颜色通道变化达到 5 才算更新。先按进程计算[相邻间隔](../../benchmarks/round9/long.intervals.csv)，再合并计算统计量。

|[长测汇总](../../benchmarks/round9/long.pooled.csv)|第八轮|第九轮|J.A.C.K.|
|---|---:|---:|---:|
|有效间隔数|14393|14393|14398|
|每秒桌面有效更新|119.96|119.96|120.00|
|1% Low|113.80|113.76|84.70|
|0.1% Low|95.56|95.76|71.90|
|间隔中位数 / P95，毫秒|8.336 / 8.455|8.333 / 8.457|8.994 / 10.035|
|最大间隔，毫秒|16.76|16.71|15.71|
|超过 12.5 / 16.67 / 33.33 毫秒|3 / 2 / 0|3 / 2 / 0|21 / 0 / 0|
|最长连续慢间隔数|1|1|1|
|CPU 中位数|1.65%|1.79%|8.32%|
|工作集 / 私有内存，MiB|472.01 / 580.36|471.14 / 579.63|191.84 / 409.02|
|[固定节奏单步](../../benchmarks/round9/long.singles.csv) P50 / P95，毫秒|5.89 / 6.23|5.66 / 6.10|4.66 / 6.35|
|[错时单步](../../benchmarks/round9/phase.singles.csv) P50 / P95，毫秒|6.27 / 10.16|6.71 / 10.47|4.61 / 7.17|

Low 用最慢对应比例的平均间隔换算每秒更新数，数量向上取整。第九轮的两次 1% Low 为 114.34 和 113.21，0.1% Low 为 101.12 和 92.78。合并后 0.1% Low 仅由 15 个间隔决定。两版各有 2 个慢间隔出现在起步首秒，另有 1 个在之后。长测相差很小，没有可确认的持续移动流畅度提升。

固定节奏是在长测之后每 250 毫秒滚动一次，每版共 24 次。与 J.A.C.K. 的中位数差距从 1.23 缩至 1.00 毫秒。[错时单步](../../benchmarks/round9/phase.pooled.csv)另开两个进程，每次预热 2 秒、运动 4 秒后，分散至 12 个名义刷新时刻，各 36 次。中位数差距从 1.65 扩大至 2.10 毫秒。错时测试前的短运动共 956 个间隔，第九轮有 1 个 16.84 毫秒的间隔，导致短测 0.1% Low 从 114.22 降到 59.39，这一项只取单个最慢间隔，未混入长测。

**错时单步复核**　固定节奏和错时结果方向不同，因此在同一时段按第八轮、第九轮、第九轮、第八轮[追加四组](../../benchmarks/round9/check.csv)。两版分别 72 次，未出现直出回退或采集漏样。[复核中位数 / P95](../../benchmarks/round9/check.pooled.csv)从 6.92 / 10.75 变为 6.79 / 10.94 毫秒。中位数没有重现首批的退步。将[首批](../../benchmarks/round9/phase.singles.csv)和[复核](../../benchmarks/round9/check.singles.csv)所有单步样本按版本合并，每版 144 次，第八轮为 6.57 / 10.51，第九轮为 6.73 / 10.57 毫秒。J.A.C.K. 仍只有首批 72 次，未参加复核。不能据此认定单次响应已经稳定改善。

[连续操作估算](../../benchmarks/round9/matched.csv)用 40 毫秒窗口内的唯一画面位置匹配输入。两次中位数第八轮为 9.32 和 9.39 毫秒，第九轮为 9.23 和 9.37 毫秒，J.A.C.K. 为 4.68 和 4.63 毫秒。折返处无法唯一匹配的样本不参与计算。


## 四视图换图与应答

本轮两版各使用同一窗口交替载入 arte_drift 和 Cinema 各 10 次。四视图的 3D 子窗为 320×252。[加载分段](../../benchmarks/round9/load.csv)仅取 Cinema 的 10 次中位数。显式挂载 WAD 从 21.55 增至 22.15 毫秒，首次 3D 绘制从 89.18 降至 75.48 毫秒，首次处理事件从 125.78 降至 112.43 毫秒。后者包含测试等待和绘制，不能重复累加。

|[两张图合计的窗口应答](../../benchmarks/round9/ui.csv)|第八轮|第九轮|
|---|---:|---:|
|[第八轮原始探针](../../benchmarks/round9/r9loadBase.ui.csv)与[第九轮原始探针](../../benchmarks/round9/r9loadNew.ui.csv)样本数|370|359|
|P50 / P95，毫秒|3.37 / 23.04|3.65 / 168.65|
|P99 / 最长，毫秒|210.58 / 226.04|205.25 / 210.33|
|超过 150 / 180 / 200 毫秒的次数|18 / 15 / 10|18 / 10 / 5|
|完成第 20 次载入，秒|11.26|10.93|
|末次私有内存，MiB|939.29|894.21|

探针在第 2 次加载后开始，WM_NULL 收到应答后再等待约 5 毫秒发送下一次。两版超过 150 毫秒的均为 18 次，比例从 4.86% 变到 5.01%，跨过了 5% 边界。P95 从短应答的末端跳到了长应答的开头。较长停顿缩短，但停顿次数仍多。每版只有一组交替加载，不以单组[旧版内存记录](../../benchmarks/round9/r9loadBase.csv)和[新版内存记录](../../benchmarks/round9/r9loadNew.csv)推断长期占用或泄漏情况。

## 构建和回归

在已配置的 MSVC x64 开发环境运行。测试资源、桌面采样、首帧统计和对照方式见[测试工具说明](../../tools/performance/README.md#第九轮-cinema-首帧和标记绘制)。

```powershell
$w = "build_qa/vk-perf-r9"
cmake --build $w --target gams_ui_tests gams gams_tests --parallel 5
$env:QT_QPA_PLATFORM = "windows"
$env:QT_WIDGETS_RHI = "0"
& "$w/gams_tests.exe" "--gtest_filter=Map*.*:Brush*.*:Entity*.*:Wad*.*"
& "$w/gams_ui_tests.exe" "--gtest_filter=ViewPerformance.*:Vulkan*.*:OpenGL*.*:Hardware/BrushRendererTest.*:PointPicking.*:BspTransfer.*:BspWorkspace.*:*RendererChoice*:*MainViewport*:*PerformancePanel*:*ClipVisibilityControls*:*FourViewPick*:*WalkFps*:*Slider*:*UndoRedo*:*EnvSpriteRenders*:*Sprite*:*VulkanNativePresentation*:EditorLayoutTest.LargeNativeMapKeepsPreviousSceneUntilReady:MapImport.*:EditorMaterials.*:*DenseGrid*:*GridWire*:*ModelSettingsDraw*:*ZoomAtExactGridCenter*:*GridCameraGuide*"
& "$w/gams.exe" --smoke-test
$env:QT_QPA_PLATFORM = "offscreen"
& "$w/gams_ui_tests.exe" "--gtest_filter=BspTransfer.OpenSearchCopyAndBothPasteCommandsPreserveDraftAndSource:BspWorkspace.CopyFiveFaceDoorAndPasteFromViewWithShortcuts:BspWorkspace.CopyZeroFaceTriggerAndPasteFromViewWithShortcuts:BspWorkspace.LocateBrushCopyFromViewAndPasteInPlaceAfterTabChange:BspWorkspace.OpenActionAddsReadOnlyTabCopiesToDirtyMapAndClosesWithoutChangingUndo"
Remove-Item Env:QT_QPA_PLATFORM
python -B tools/performance/test_display.py
```

- Windows 核心 52 项通过。界面 158 项中 150 项通过，8 项跳过，含 Vulkan 原生直出与回退、纹理生命周期、OpenGL、渲染器切换和 F5 设置恢复。主程序冒烟退出码 0。
- 5 项 BSP 在离屏模式重跑通过，该模式未初始化 Vulkan。其余 3 项跳过的是需额外场景的 EditTiming 和 BspRoute，以及不适用于 OpenGL 的 Vulkan 光追设备测试。未运行默认禁用的用例，未做全仓测试。
- 性能工具合成回归 13 项通过。新增 [first_draw.py](../../tools/performance/first_draw.py) 跳过示例场景和后续重传，把首次上传耗时与后续绘制调用数分开记录。合成大图计时使用 GAMS_LOAD_TRACE=1 和 ViewPerformance.LargeOpaqueMipmapScan。
