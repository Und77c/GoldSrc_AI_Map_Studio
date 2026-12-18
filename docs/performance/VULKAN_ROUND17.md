# 第十七轮 · 四张真实 MAP 的线框转向和 F5

2026-12-17。等 beta.20 发布会话结束后，以 `550f813` 为基线。Windows x64、MSVC 2022 Release、Qt 6.8.1、RTX 5070、驱动 576.88。测试程序的控制台分别确认线框和 F5 使用 Vulkan。两个版本使用同一份 [MapMotion 测试](../../tests/integration/terrain_motion.cpp)，每个场景和模式各独立启动两次。时长单位均为毫秒，P95 表示 95% 的样本不超过该值。

## 线框快速转向

最大化 3D 窗格，原生 1004×647 像素，模型距离不限，远裁剪 32768，关闭模型和纹理动画、限帧与直出。以地图自动取景为起点，右键连续移动，每步横移 15 像素，约 5.25°，在左右约 168° 之间往返。同步测量 256 步输入与重绘，再点击 48 次，最后每 8 毫秒发一次转向输入，持续 4 秒。每图每版共 512 步同步绘制、96 次点选、994 个窗口重绘间隔。下表为中位数 / P95。

| 地图 | 同步绘制，前 → 后 | 窗口重绘间隔，前 → 后 | 点选事件，前 → 后 |
|---|---|---|---|
| 1930te_v2 | 6.12 / 7.04 → 1.34 / 1.73 | 8.00 / 8.60 → 8.00 / 8.65 | 10.03 / 10.62 → 10.03 / 10.69 |
| cj_1937_Cinema | 1.35 / 1.69 → 1.33 / 1.63 | 8.00 / 8.71 → 8.00 / 8.90 | 0.62 / 0.82 → 0.61 / 0.80 |
| arte_drift | 1.28 / 1.54 → 1.28 / 1.56 | 8.00 / 8.56 → 8.00 / 8.66 | 0.10 / 0.18 → 0.10 / 0.16 |
| arte_dela | 1.32 / 1.69 → 1.29 / 1.55 | 8.00 / 8.76 → 8.00 / 8.87 | 0.07 / 0.11 → 0.09 / 0.14 |

两版线框转向均没有超过 16.67 毫秒的窗口重绘间隔。1930te_v2 另开 `GAMS_INTERACTION_TRACE` 与 `GAMS_VIEW_TRACE` 诊断，第 20 至 260 帧的模型上传量中位数由 9,140,424 降到 6,120 字节。合成风扇在静止时换角度也会重传 128,928 字节，改后为零。真实地图仍要传动态标记，缓存只保留连续且在预算内的几何。线框有了更多绘制余量，窗口间隔与点选没有测出提速。点选仅计派发至返回。

## F5 固定镜头对照

切回纹理模式，按 F5 并处理首个重绘请求。进入耗时取两次中位数。随后在模拟时钟第一次推进前，从出生位置上方 28 个单位开始，水平视角 85°。每步 X、Y 各加 2，偏航从 45° 开始每步减 2.8125°。第一圈 128 帧，立即原路再跑 128 帧，每图每版每圈共 256 帧。这样能固定灯光闪烁的相位。首圈仍包含首次看到某些表面时的准备工作。超时帧按 60 Hz 的 16.67 毫秒参考线计数。

| 地图 | 进入，前 → 后 | 首圈中位数 / P95，前 → 后 | 首圈超时帧，前 → 后 | 第二圈中位数 / P95，前 → 后 |
|---|---|---|---|---|
| 1930te_v2 | 1390.26 → 342.18 | 13.58 / 95.92 → 9.10 / 31.64 | 113 → 47 | 3.80 / 11.48 → 3.80 / 11.96 |
| cj_1937_Cinema | 10869.75 → 679.52 | 73.02 / 344.47 → 16.68 / 33.07 | 198 → 128 | 9.09 / 13.72 → 9.23 / 13.78 |
| arte_drift | 142.82 → 122.52 | 4.61 / 13.88 → 4.21 / 12.77 | 3 → 2 | 3.52 / 10.06 → 3.49 / 9.93 |
| arte_dela | 52.58 → 26.93 | 3.35 / 23.64 → 3.54 / 10.94 | 24 → 6 | 3.40 / 7.35 → 3.47 / 7.11 |

Cinema 首圈最慢帧由 840.91 降至 76.44，1930te_v2 由 340.79 降至 137.29。第二圈没有稳定收益，Cinema 新版有 3 帧超过 16.67，最长 31.21，旧版为零。四图两轮共比较 128 对线框和 256 对 F5 图像的 SHA-256，全部一致。截图在计时外进行，排除子窗口和 HUD。

## 实窗移动

另开进程，从自动出生点按 W 步行 4 秒，按 V 后按 W 飞行并持续右键转向 4 秒。记录 Qt 绘制事件开始时间。步行只统计相邻两次重绘位置变化的间隔。1930te_v2 前进约 444 单位后停住，静止期间闪灯仍会触发重绘。飞行统计全部间隔，原地转向也会改变画面。慢帧会使定时器少发输入，实窗路线会随之变化，固定轨迹用于同视角比较。

| 地图 | 步行中位数 / P95，前 → 后 | 飞行间隔数，前 → 后 | 飞行中位数 / P95，前 → 后 | 飞行最大间隔，前 → 后 |
|---|---|---|---|---|
| 1930te_v2 | 10.00 / 15.35 → 10.00 / 15.38 | 440 → 1194 | 5.98 / 93.34 → 5.15 / 11.29 | 296.27 → 73.28 |
| cj_1937_Cinema | 10.35 / 12.81 → 10.12 / 12.40 | 85 → 764 | 66.66 / 294.22 → 8.00 / 25.41 | 512.82 → 72.84 |
| arte_drift | 10.02 / 11.07 → 10.03 / 11.14 | 1416 → 1452 | 5.11 / 9.76 → 5.05 / 9.23 | 21.00 → 17.21 |
| arte_dela | 10.01 / 10.92 → 10.01 / 10.89 | 1503 → 1608 | 4.88 / 7.78 → 4.91 / 7.59 | 94.83 → 41.10 |

Cinema 原版两轮分别重绘 42、45 次，未达到每段超过 100 次的测试要求。新版为 374、392 次。其飞行间隔超过 16.67 毫秒的比例从 49/85 降至 76/764。1930te_v2 从 81/440 降至 38/1194。步行没有稳定提速。转动与位移可分别触发绘制，短间隔不表示模拟加速。完整样本数、P99、最大值和超时计数见[统计表](../../benchmarks/round17/summary.csv)。

## 证据和限制

基线在 1930te_v2 的首次 F5 绘制诊断中耗时约 1389 毫秒，Vulkan 命令记录约 35 毫秒，计时查询约 0.15 毫秒。结合相同镜头第二圈的耗时和修改后的对照，确认首次光照准备是主要开销之一。大面可以按光源分工，结果按原顺序相加。相邻采样点优先检测上一条光线遇到的遮挡物，未命中再完整查找。太阳光继续按最近交点判定天空。未减少光源、模型、采样点或视距。没有单独量化每一项改动的贡献。

按 [HINT 与 VIS 排查说明](../qa/hint-vis.md)核对慢帧。Cinema 起点为 (−1328, −169, 11)，1930te_v2 为 (−702, −1474, −573)。这里加载源 MAP，编辑器没有使用编译后 BSP 的叶区或 PVS。未发现需要改图验证的 PVS 证据。没有修改地图、编译 BSP 或启动游戏。

复用了[首轮地图指纹](../../benchmarks/benchmark_config.json)对应的四份本地副本、同目录 WAD 与模型。Cinema 仍有 272 个未成形笔刷和 NULL 纹理警告，arte_dela 仍有 1 个未成形笔刷和多项缺材质警告。测量只覆盖能显示的内容。未测显示器实际呈现间隔、端到端延迟、长时间运行、其他显卡、32 位程序或真实地图直出。beta.20 主程序已移除 OpenGL 后端，未作跨后端比较。

## 回归

运行 `cmake --build build_qa/round17/bin -j 8 --target gams_ui_tests gams` 后，按下列 GoogleTest 过滤条件运行原生窗口回归。设置 `GAMS_TERRAIN_CSV` 为新文件，`GAMS_BOUNDARY_QA=1`。首轮 199 项通过，7 项需要另给输入。补测包含本轮真实 MAP，另用第十一轮的 turbine 与 Reef、12 秒换图、第十二轮的 Pick、第十四轮动画素材 8 秒及合成 room.bsp。206 个启用用例最终均通过。原有禁用计时用例未运行。35,881 笔刷合成地形另测直出，直出和普通窗口的 360 帧线段数及 24 张抽查画面摘要均与第十六轮相同。

```text
--gtest_filter=ViewPerformance.*:WalkEntities.*:Vulkan*.*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:EditorLayoutTest.*Renderer*:EditorLayoutTest.Vulkan*:EditorLayoutTest.*Walk*:EditorWalkControls.*:BspTransfer.Vulkan*:BspWorkspace.Vulkan*:MapEditor.PerspectiveDragsVisibleModelAndSpritePixelsWithSharedDestinationWire:TextureLights.*
```

## 复现

在仓库根目录运行。使用相同的 x64 Release 配置分别构建 `gams_ui_tests`。基线为 `550f813` 加本轮测试，保留为 `before.exe`。新程序沿用目标名。输出使用空目录，测试不会覆盖已有 CSV。已知旧版 Cinema 飞行不足 100 次重绘会触发性能断言，该轮 CSV 仍完整，需检查日志确认没有其他错误。汇总脚本用最近秩法计算分位数，并检查画面摘要。

```powershell
$q = "$PWD/build_qa/round17"
$out = New-Item -ItemType Directory "$q/recheck" -ErrorAction Stop
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:GAMS_BENCH_DIRECT = "0"
foreach ($tag in 'old1','old2','new1','new2','live1','live2','walk1','walk2') {
    $exe = if ($tag -match '^(old|walk)') { 'before' } else { 'gams_ui_tests' }
    $env:GAMS_MOTION_FIXED = [int]($tag -match '^(old|new)')
    foreach ($map in '1930te_v2','cj_1937_Cinema','arte_drift','arte_dela') {
        $env:GAMS_MOTION_MAP = "$PWD/build_qa/vk-perf-r1/scenes/$map/$map.map"
        $env:GAMS_MOTION_CSV = "$out/$tag-$map.csv"
        & "$q/bin/$exe.exe" --gtest_filter=ViewPerformance.MapMotion *> "$out/$tag-$map.log"
        if ($LASTEXITCODE) { Write-Warning "检查 $out/$tag-$map.log" }
    }
}
Remove-Item Env:GAMS_MOTION_MAP,Env:GAMS_MOTION_CSV,Env:GAMS_MOTION_FIXED,Env:GAMS_BENCH_DIRECT
python -B benchmarks/round17/compare.py $out
```
