# 门开合路径优化专项 · 2026-12-24

[本地测试版](../../build_qa/door-opt-1224/gams.exe) · [使用说明](../../apps/desktop/README.md#在-map-里看门怎么开) · [原压力测试](door-stress-1224.md)

每个视图最多显示 32 扇门的开合路径。选中项优先，3D 按镜头到门包围盒的距离、2D 按投影中心到视图中心的距离排序。同距时用实体编号固定顺序。超出上限的门仍可点选。3D 超过 1024 单位、2D 缩放低于 0.125 或投影最长边小于 16 像素都不显示，选中也沿用这些远景规则。

## 功能实测

- [改动前的三项失败](../../build_qa/door-opt-1224/red/result.log)分别复现 40 扇门无上限、50 扇门仅有 3 条不同侧视路径却全部绘制、旋转门重叠。加入了对隐藏门板及相对转轴深度的检查。[专项代码](../../tests/integration/door_preview.cpp)覆盖平移、旋转、复合门、轴向运动、点选、移动相机和去重。
- [100% 日志](../../build_qa/door-opt-1224/final100/result.log)与[150% 日志](../../build_qa/door-opt-1224/final150/result.log)各 11/11 通过。[100% 设备记录](../../build_qa/door-opt-1224/final100/result.xml)与[150% 设备记录](../../build_qa/door-opt-1224/final150/result.xml)确认旧 opengl 设置下使用 Vulkan。100% 的[点击截图](door-path-1224-door.png)、[2D 多门图](door-path-1224-near-2d.png)、[3D 多门图](door-path-1224-near-3d.png)与原版文件逐字节相同。[启动检查](../../build_qa/door-opt-1224/smoke.log)退出码 0。默认启动版本不变。
- 2048 扇纵向重叠时，单独重绘 XZ 侧视图的 P95 从 98.07 降至 5.97 ms。对照[优化前截图](../../build_qa/door-opt-1224/before/far2048-on.png)和[优化后截图](../../build_qa/door-opt-1224/after/far2048-on.png)，门本身仍在，远处的 3D 预览全部隐藏，侧视图保留靠中心的不同路径。

## 同机对比

各格单位为毫秒，依次为优化前中位数 / P95 → 优化后中位数 / P95。P95 表示约 95% 的样本耗时不超过该值。数值越小，等待越短。前后两轮均开启门预览。

| 合成场景 | 未选中时转动 3D | 选中后转动 3D | 点击并处理重绘 |
|---|---:|---:|---:|
| 平移门 4 | 0.93 / 1.24 → 0.95 / 1.24 | 0.84 / 1.05 → 0.80 / 1.02 | 3.78 / 4.25 → 3.46 / 3.90 |
| 平移门 16 | 2.29 / 2.77 → 2.10 / 2.70 | 1.38 / 1.71 → 1.34 / 1.68 | 6.99 / 7.24 → 5.29 / 5.75 |
| 平移门 64 | 6.66 / 7.47 → 3.36 / 3.83 | 3.19 / 3.81 → 1.88 / 2.24 | 15.01 / 15.41 → 8.86 / 9.23 |
| 平移门 128 | 10.36 / 10.93 → 3.42 / 3.87 | 4.96 / 5.29 → 1.94 / 2.31 | 25.40 / 25.77 → 10.86 / 11.47 |
| 平移门 256 | 18.36 / 19.37 → 3.50 / 3.75 | 8.40 / 8.85 → 2.08 / 2.32 | 45.76 / 47.27 → 13.77 / 14.36 |
| 平移门 512 | 33.39 / 36.23 → 3.60 / 4.03 | 15.18 / 16.23 → 2.19 / 2.46 | 80.31 / 82.00 → 13.46 / 13.90 |
| 双向旋转门 64 | 12.64 / 13.15 → 6.92 / 7.40 | 6.54 / 7.05 → 3.77 / 4.20 | 30.04 / 31.69 → 14.71 / 15.21 |
| 双向旋转门 256 | 44.06 / 48.03 → 6.91 / 7.33 | 23.51 / 24.48 → 3.83 / 4.17 | 101.58 / 105.80 → 20.84 / 21.70 |
| 2048 扇纵列，近处 16 | 3.37 / 3.84 → 3.31 / 3.92 | 3.41 / 4.25 → 2.54 / 2.84 | 104.50 / 106.38 → 11.07 / 11.76 |
| 2048 扇纵列，近处 0 | 1.55 / 1.80 → 1.55 / 1.73 | 2.27 / 2.78 → 1.88 / 2.17 | 103.22 / 106.29 → 10.18 / 10.70 |
| 2048 扇分散，近处 16 | 3.26 / 4.17 → 3.07 / 3.51 | 2.40 / 2.76 → 2.32 / 2.57 | 5.42 / 5.81 → 5.39 / 5.99 |

两轮各 11 个场景。每个场景各重复两轮，去除预热后累计 96 次 3D 同步转动、48 次选中转动、每个 2D 视图 40 次重绘、32 次交替点击。每步记录到一次对应视图绘制。512 扇平移门未选中时，超过 16.67 ms 的 3D 样本从 96/96 降至 0/96。256 扇双向旋转门点击后仍有 32/32 次超过 16.67 ms。少量门和分散场景有小幅双向波动，未验证这类场景有稳定提升。

## 环境和复现

基线为 `7db42e6` 和原有工作区，[状态](../../build_qa/door-opt-1224/baseline.txt)含 376 个未暂存变动及 44 个未跟踪文件。[旧实现](../../build_qa/door-opt-1224/before.cpp)与[旧测试](../../build_qa/door-opt-1224/before-tests.cpp)已保留。Windows x64，MSVC 2022，Qt 6.8.1 Widgets，Ninja Release，GoogleTest，RTX 5070。压力测试为 100% 缩放，窗口 1540 × 940，3D 和顶视图均为 628 × 422。使用相同配置、场景、相机轨迹和操作序列。数据为同步重绘间隔及点击至处理完本轮刷新，未计入显示器输出延迟。

- [旧版构建](../../build_qa/door-opt-1224/build.log) · [运行记录](../../build_qa/door-opt-1224/before/result.log) · [逐次数据](../../build_qa/door-opt-1224/before/raw.csv) · [分轮](../../build_qa/door-opt-1224/before/rounds.csv) · [汇总](../../build_qa/door-opt-1224/before/summary.csv)
- [新版构建](../../build_qa/door-opt-1224/after-build.log) · [运行记录](../../build_qa/door-opt-1224/after/result.log) · [逐次数据](../../build_qa/door-opt-1224/after/raw.csv) · [分轮](../../build_qa/door-opt-1224/after/rounds.csv) · [汇总](../../build_qa/door-opt-1224/after/summary.csv) · [程序摘要](../../build_qa/door-opt-1224/after.sha256)
- [专项配置](../../build_qa/door-opt-1224/focus.cmake) · [压力测试代码](../../build_qa/door-opt-1224/door_stress.cpp) · [统计脚本](../../build_qa/door-opt-1224/summary.py) · [构建脚本](../../build_qa/door-opt-1224/build.cmd)

从项目根目录执行下列 PowerShell 复测新版。压力脚本沿用上轮四轮编号，保留启用预览的两轮。旧版构建时使用同一测试代码，设置 `GAMS_DOOR_BASELINE=1` 只更改数量断言。重新构建请在新建的 build_qa 子目录复制专项配置、构建脚本、压力代码、统计脚本和 run.ps1，创建 tmp，替换 build.cmd 的目录名后在项目根目录运行，避免覆盖现有证据。

```powershell
$b='build_qa/door-opt-1224'
$env:PATH="$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:TEMP="$pwd/$b/tmp"
$env:TMP=$env:TEMP
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    & "$b/gams_ui_tests.exe" '--gtest_filter=DoorPreview.*'
}
& "$b/run.ps1" -Name repeat -Reps 4
Start-Process -FilePath "$pwd/$b/gams.exe" -WindowStyle Hidden -Wait -ArgumentList '--smoke-test'
```

仅使用合成数据和临时设置。未验证真实地图、长时运行、超高分辨率下的性能，未估算实际游戏帧率。未启动游戏或 HLDS，未做全量回归、打包或发布。

## 清理

按[清单](../../build_qa/door-opt-1224/cleanup.csv)清理本轮独立目录内的编译中间文件、重复截图和缓存，保留程序、依赖、测试源、日志及测量数据。
本轮移除 449 个文件，按文件长度实测合计 468143602 字节（446.46 MiB）。清单残留 0 项。
