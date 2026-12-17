# 第十轮 · Cinema 起步与贴图上传

2026-12-16。基线为 da5581d 加第九轮结束时的工作区。开始时暂存区为空，65 个受跟踪文件有修改，另有 26 个未跟踪条目。保留原有改动。本轮在 build_qa/vk-perf-r10 单独构建 MSVC 2022 x64、C++20、Qt 6.8.1、Release 测试版，GAMS_VIEWPORT_LAB=OFF，未打包。

**实测摘要**　原生 1080p 首帧缩短约 21%。每版两轮 60 秒长测，慢间隔从 3 个降至 1 个，起步专题从 4 个降至 1 个。固定节奏单步略慢，错时单步有所改善，尚未追平 J.A.C.K.。

## 实测范围

- Windows 主屏，RTX 5070，原生 1920×1080 Vulkan 直接呈现。沿用[第九轮](VULKAN_ROUND9.md)的自动取景和桌面回放条件。桌面测试按 120 Hz 输入，保持贴图过滤，不改系统刷新率、分辨率和桌面合成设置。实际直出需要在性能设置中开启。
- cj_1937_Cinema.map 及生成 WAD 均来自隔离测试副本。5310 个笔刷、32218 个面、65152 个三角形、425 个点实体，原有 272 个省略网格及 NULL 贴图提示仍在。MAP 预览没有编译后的 BSP 可见集。相同往返过程中，慢间隔集中在相对刷新时刻变化的一小段时间，没有证据指向地图遮挡问题。未编辑、编译或安装地图。
- 应用内两版及四视图交替载入重新实测。第九轮首帧基线仅增加相同分段计时。桌面对照从第九轮和 J.A.C.K. 第八轮的同条件原始记录重新统计，其中 J.A.C.K. 错时单步本轮重新测量。J.A.C.K. 第二轮长测有 1 次 DXGI 合并采样。未验证其内部渲染、相机轨迹完全等同，未测鼠标硬件或面板延迟。
- 桌面按 600×4 像素的采样带比较，至少 120 像素有通道变化达到 5 算一次更新。相邻间隔超过 12.5 毫秒算慢。按进程计算间隔后合并，Low 为最慢相应比例间隔的均值换算的每秒更新数，个数向上取整。输入至桌面变化由独立观察器计时。应用内重绘速度另列。

## 修改和复现

**起步第二帧**　[第九轮开日志复测](../../benchmarks/round10/r10baseTrace.csv)的第 3 次起步中，第二步到刷新约剩 3.91 毫秒，近期绘制中位数 1.89 毫秒，仍设了 5 毫秒定时器。首两次桌面变化相隔 16.61 毫秒。合成用例 DesktopKeepsEarlyStartWhenBothStepsHaveTime 先复现了这 5 毫秒。现在[主屏计时](../../apps/desktop/view_pacing.cpp)从第一步就取样。刷新周期 8～10 毫秒、余量不小于 3.1 毫秒且超过近期成本至少 1.2 毫秒时，允许后续输入沿用较早的刷新目标。首步仍立即绘制，失去节奏或转入较晚目标时清除该状态。

**透明工具面**　Cinema 源文件有 15881 个 NULL 面。[静态场景](../../apps/desktop/walk_gpu.cpp)保存可用工具面的平面、索引和中心。[重绘](../../apps/desktop/editor_render.cpp)仅在复用静态笔刷且 GPU 混合透明工具面时读取，保留每帧剔除、排序、透明度和实际贴图采样。选面预览、软件混合和动态实体沿用原路径。测试覆盖移动、隐藏分组、换贴图和丢弃场景。

[仅调整调度时的诊断](../../benchmarks/round10/r10pilotTrace.csv)和[加入工具面缓存后的诊断](../../benchmarks/round10/r10cacheTrace.csv)第 3 次起步首两幅变化相隔 8.29 和 8.43 毫秒。样本带逐帧日志，基线有一次输入延后达 7.55 毫秒，未并入主表。pose 为前 64 毫秒采样带哈希对照第四轮 r4prevB 的估算位置。submit_ms 仅在匹配到唯一一次 CPU 提交返回时填写，未测 GPU 完成时间，不能把提交后的等待全部归因于桌面合成。

**首次上传**　逐张上传改用原始字节的试验没有稳定节省，已撤回。[Vulkan 后端](../../apps/desktop/brush_vulkan.cpp)现在尝试把至少 16 张、合计 4～64 MiB 的新贴图共用一个主机可见缓冲区，批量转换布局并复制，再由 QRhi 生成多级纹理。只选择无行填充的 ARGB32 新图且需要多级纹理的情况。显存条件不足、申请失败、上一批还在使用时回退。直出用栅栏检查前一批是否完成，下次绘制或销毁时回收，空闲时可能保留一批临时内存。离屏回读完成后回收。没有改变 WAD 文件校验、解析、纹理精度或过滤设置。

## 首帧、应用内重绘和四视图加载

[独立启动明细](../../benchmarks/round10/first.csv)每版两批，每批 3 次。依次为基线、新版、新版、基线。先显示示例房间，再打开 Cinema，取 open_ms 后的首次场景上传。未清空系统和驱动缓存。本节和桌面截图在最后一次连续导航定时器调整之前采集，定时器不参与打开、首次绘制及固定相机重绘。

|原生 1080p，毫秒中位数|第九轮|第十轮|
|---|---:|---:|
|打开 MAP|100.34|99.67|
|显式挂载 WAD 的目录和贴图处理|21.66|21.30|
|6 次平面绘制合计|51.50|51.29|
|3D 首帧到上传统计点|67.41|53.21|
|其中 Vulkan 录制|36.75|21.74|
|其中提交收尾|7.95|8.84|
|整个 3D 窗口绘制|67.46|53.26|
|平面与 3D 窗口绘制合计|118.93|104.55|

3D 首帧减少约 **21.1%**，两版范围为 65.79～68.90 与 52.40～54.02 毫秒。每次均上传 11727360 字节几何、45181952 字节贴图，新版 6 次均命中合并路径。录制中的贴图准备从 0.30 增至 5.81 毫秒，开始绘制与处理待上传数据从 22.23 降至 1.78 毫秒，录制的其他部分变化较小。分项均为 CPU 墙钟计时，无法拆出 GPU 单独处理时间。WAD 处理有一次达 30.95 毫秒，未证实提速。逐次求和后再取中位数，绘制合计不含事件等待。

|[应用内时间](../../benchmarks/round10/internal.csv)，毫秒|第九轮 P50 / P95|第十轮 P50 / P95|
|---|---:|---:|
|固定视角|0.680 / 0.885|0.678 / 0.880|
|旋转|0.693 / 0.898|0.686 / 0.873|
|点选|0.439 / 0.520|0.442 / 0.532|

每进程 720 次固定视角、240 次旋转、100 次点选。各进程分位数再取中位数。旋转吞吐增加 0.75%，点选略慢。首条定期统计均为 67704 个三角形、534 次绘制、0 字节回读。[前半组](../../benchmarks/round10/view.csv)和[后半组](../../benchmarks/round10/viewMore.csv)应用内图像及点选摘要一致。[桌面起点、前进和返回截图](../../benchmarks/round10/pixels.csv)分别有 25390、26260 和 27943 个像素变化，单通道差异均不超过 1/255。

**四视图交替加载**　同窗口交替打开 arte_drift 和 Cinema 各 10 次，3D 子窗为 320×252。仅取 [Cinema 的 10 次](../../benchmarks/round10/load.csv)，显式挂载 WAD 为 21.61 → 21.46 毫秒，首次 3D 绘制 74.49 → 53.59 毫秒，首次处理事件 110.92 → 101.18 毫秒。处理事件包含等待和绘制，不能重复相加。新版 20 次换图均使用批量上传。

|[两张图合计窗口应答](../../benchmarks/round10/ui.csv)|第九轮|第十轮|
|---|---:|---:|
|[基线](../../benchmarks/round10/r10loadBase.ui.csv)及[新版](../../benchmarks/round10/r10loadNew.ui.csv)样本数|370|393|
|P50 / P95，毫秒|3.47 / 21.83|3.77 / 18.80|
|P99 / 最长，毫秒|200.35 / 207.75|172.07 / 178.53|
|超过 150 / 180 / 200 毫秒次数|17 / 11 / 4|7 / 0 / 0|
|20 次加载完成，秒|10.99|10.77|
|末次私有内存，MiB|929.85|843.01|

探针从第 2 次加载后开始，收到 WM_NULL 应答后再等约 5 毫秒发送下一次。长停顿减少，短应答中位数略升。每版仅一次交替测试，无法从[基线](../../benchmarks/round10/r10loadBase.csv)和[新版](../../benchmarks/round10/r10loadNew.csv)的末次内存差值推断长期占用。

## 连续移动的刷新边界

**候选版回退**　工具面缓存让绘制变快之后，前两次 60 秒测试却出现 74 和 66 个慢间隔。最长连续 3 个。第二轮甚至有 3 个接近 25 毫秒的间隔。两轮都集中在第 31～40 秒，起步首秒和其他时段没有复现。对比起步诊断中第 2 次变化起的近期绘制成本估计，中位数从 1.80 毫秒降到 1.25 毫秒。这个诊断只能说明绘制耗时变化，无法直接推算桌面响应。

**边界复现**　把名义提前量固定为 1 毫秒，预热 2 秒，运动 6 秒，开启独立提交日志。原本已经选定下一次刷新，但余量少于 1 毫秒时会取消等待。用 1.15 与 0.85 毫秒余量交替回放，FastDesktopFramesStayLateAcrossTheLastTimerTick 在修复前失败。现在只在连续输入已经瞄准下一次刷新、周期为 8～10 毫秒时，保持定时器到刷新边界之后。离散操作仍然立即执行。

[修复前](../../benchmarks/round10/r10edgeBefore.timers.csv)和[修复后](../../benchmarks/round10/r10edgeAfter.timers.csv)各有 720 个 pace 样本。取余量小于 1 毫秒、输入间隔在 6.26～10.41 毫秒的样本，立即绘制的记录从 355/355 变成 0/347。[桌面慢间隔](../../benchmarks/round10/edge.csv)从 30 个降至 1 个，峰值从 25.03 降到 16.57 毫秒。剩余一次发生在首秒。无法确定每步 GPU 执行和 DWM 合成各占多少。该诊断和未修复的候选版均不混入最终版的长测。

## 反复起步

[每版 12 次](../../benchmarks/round10/starts.csv)，预热 4 秒后回放 24 秒。每 2 秒输入 160 步，之后静止约 2/3 秒。名义刷新提前量依次为 4.25、2.5、3.5、5 毫秒，循环三次。每次从第一步实际输入开始统计一秒，不跨越静止段。

|指标|第九轮|第十轮候选|第十轮最终|J.A.C.K.|
|---|---:|---:|---:|---:|
|首次变化中位数，毫秒|5.71|5.25|5.81|4.62|
|首秒最长间隔，毫秒|16.76|16.69|16.63|14.34|
|首秒慢间隔数|4|1|1|1|
|最长连续慢间隔数|1|1|1|1|
|最大发送延后，毫秒|1.21|1.08|1.34|1.20|

两批新版各有一个慢间隔，均出现在第 2 次起步。最终版 2580 次直出检查没有回退。起步后停顿次数减少，但首次变化中位数略慢于上轮。12 次样本不足以证明所有相位都能消除慢间隔。

## 桌面长测和单步

[每版两次](../../benchmarks/round10/long.csv)，各预热 16 秒、运动 60 秒、7200 步，名义提前量 4.25 毫秒。每进程后接 12 次固定节奏单步，每 250 毫秒一次。第十轮最终版运动输入延后不超过 1.32 毫秒，DXGI 未报告合并采样，[18455 次直出检查](../../benchmarks/round10/long.presentation.csv)未回退。

|[合并结果](../../benchmarks/round10/long.pooled.csv)|第九轮|第十轮候选|第十轮最终|J.A.C.K.|
|---|---:|---:|---:|---:|
|有效间隔|14393|14253|14395|14398|
|每秒桌面更新|119.96|118.79|119.97|120.00|
|1% Low|113.76|60.13|115.52|84.70|
|0.1% Low|95.76|54.30|107.34|71.90|
|P50 / P95，毫秒|8.333 / 8.457|8.333 / 8.467|8.332 / 8.464|8.994 / 10.035|
|最长间隔，毫秒|16.71|25.03|16.71|15.71|
|超过 12.5 / 16.67 / 33.33 毫秒|3 / 2 / 0|140 / 31 / 0|1 / 1 / 0|21 / 0 / 0|
|最长连续慢间隔数|1|3|1|1|
|CPU 中位数|1.79%|1.35%|1.38%|8.32%|
|工作集 / 私有内存，MiB|471.14 / 579.63|470.77 / 579.96|470.55 / 580.21|191.84 / 409.02|
|[固定节奏单步](../../benchmarks/round10/long.singles.csv) P50 / P95，毫秒|5.66 / 6.10|5.73 / 6.14|5.76 / 6.11|4.66 / 6.35|

第十轮最终版两次 1% Low 分别为 116.18 和 114.86，0.1% Low 分别为 114.05 和 102.20。合并后比上轮约高 1.5% 和 12.1%。[逐间隔数据](../../benchmarks/round10/long.intervals.csv)中唯一的慢间隔出现在第二轮约 1.66 秒处，两轮在第 31～40 秒均未复现连续慢间隔。0.1% Low 只取 15 个最慢间隔，单次意外会明显影响结果。最长间隔和常规 P95 未改善。

**连续操作估算**　[输入到对应位置变化](../../benchmarks/round10/matched.csv)采用 40 毫秒内唯一的采样带哈希匹配，排除无法区分的折返位置。第九轮两次中位数为 9.23 和 9.37 毫秒，第十轮为 8.60 和 8.58 毫秒，J.A.C.K. 为 4.68 和 4.63 毫秒。不能直接代替单步响应。

**错时单步**　重新开两个进程，各预热 2 秒、运动 4 秒，再将 36 次独立操作分散在 12 个名义刷新时刻。第十轮和 J.A.C.K. 均为本轮实测，第九轮重新计算同条件的首批 72 次。单步期间检查每次独立输入对应一次桌面变化。短测运动段第十轮有一个 16.55 毫秒间隔，未混入长测。

|[错时 72 次](../../benchmarks/round10/phase.pooled.csv)，毫秒|第九轮|第十轮最终|J.A.C.K. 本轮|
|---|---:|---:|---:|
|中位数|6.71|6.25|5.05|
|P95|10.47|10.04|6.57|

[逐次记录](../../benchmarks/round10/phase.singles.csv)按本轮同一 J.A.C.K. 对照计算，中位数差距从 1.66 缩至 1.20 毫秒。J.A.C.K. 自身的错时中位数也从[旧对照](../../benchmarks/round9/phase.pooled.csv)的 4.61 变为 5.05 毫秒。固定节奏单步的差距从 1.00 扩到 1.10 毫秒。两组方向不同，未证实所有单次操作均有改善。

## 构建和验收

在 MSVC 2022 x64 开发环境运行，Qt 路径和测量步骤见[复测说明](../../tools/performance/README.md#第十轮-cinema-起步和贴图上传)。修改内联计时逻辑时，本机 Ninja 增量编译曾漏编引用它的测试文件。核对构建日志，重新编译 view_pacing.cpp、map_editor.cpp 和 view_performance.cpp 后复测。

```powershell
$w = "build_qa/vk-perf-r10"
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

- 核心 52 项通过。Windows 界面 162 项中 154 项通过，8 项跳过。含 Vulkan 原生直出和回退、64 张贴图源图释放和缩小采样、过滤切换、OpenGL、渲染器切换及 F5 设置恢复。主程序冒烟退出码 0。
- 5 项 BSP 用例在离屏模式重跑通过，该模式未初始化 Vulkan。剩下 3 项为需要额外场景的 EditTiming 和 BspRoute，以及不适用 OpenGL 的 Vulkan 光追设备测试。未执行默认禁用的用例或全仓测试。
- 性能工具 13 项通过，包含新旧录制日志解析。未做 Vulkan 验证层、低显存真机、其他刷新率或多屏实测。已核对原始 MAP、WAD 和隔离副本的 SHA-256。
