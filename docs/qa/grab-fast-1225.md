# arte_drift.map 的 G 移动优化实测

2026-12-25，Windows x64，MSVC 2022 Release，Qt 6.8.1，AMD Ryzen 5 5600X，NVIDIA GeForce RTX 5070，Vulkan。初始提交 `7db42e6`，保留[原有工作区状态](../../build_qa/grab-fast-1225/baseline.txt)中的 430 个条目。[本轮代码、测试与开发记录的差异](../../build_qa/grab-fast-1225/changes.diff)以改动前的工作区为准。[独立测试版](../../build_qa/grab-fast-1225/gams.exe)没有替换当前主程序。

## 实测结果

大选区提升最明显。512 个固体加 64 个点实体在远景移动时，重绘间隔中位数由 24.11 降到 11.09 毫秒，P95 由 25.97 降到 14.20 毫秒。放下时仍可感觉到短暂停顿。近景 32 加 16 的连续移动中位数几乎不变，P95 从 4.04 到 4.08 毫秒，未测出稳定提升。

| 合并两个区域和四档选区 | 优化前 | 优化后 |
| --- | ---: | ---: |
| 按 G 到首次刷新处理结束，中位数 | 47.41 ms | 24.19 ms |
| 连续移动重绘间隔，中位数 / P95 | 8.82 / 24.28 ms | 6.24 / 11.59 ms |
| 最长重绘间隔 | 42.66 ms | 16.18 ms |
| 超出 60 Hz 时间预算 | 1,479 / 7,680 | 0 / 7,680 |
| 放下过程最长未响应间隔，中位数 / P95 | 94.70 / 112.75 ms | 37.22 / 51.22 ms |
| 放下到后台任务和刷新处理完成，中位数 | 126.65 ms | 107.15 ms |

每次放下前启动 1 ms 精确定时器，记录界面相邻两次响应之间的最长间隔，含首尾区间。该值受系统调度影响。总完成时间另计后台处理和等候。两版各 48 次放下，全部通过。每个版本的 12 张同视点近景取证图逐张 SHA-256 一致，见[图像校验](../../build_qa/grab-fast-1225/screens.csv)。[启动检查](../../build_qa/grab-fast-1225/smoke.log)退出码 0。

下表为优化前 → 优化后的毫秒数。每行合并两个区域各三轮，共 960 个移动样本及 6 次抓放。除 P95 外均为中位数，数量按固体块 + 点实体填写。

| 视点和选区 | 移动 | 移动 P95 | 按 G | 放下停顿 | 放下总耗时 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 近景 4 + 4 | 2.93 → 2.87 | 3.60 → 3.55 | 40.30 → 18.56 | 106.90 → 41.52 | 117.11 → 104.13 |
| 近景 32 + 16 | 3.43 → 3.42 | 4.04 → 4.08 | 41.19 → 19.10 | 106.20 → 35.17 | 116.51 → 103.09 |
| 近景 128 + 32 | 5.63 → 4.23 | 6.21 → 5.48 | 41.69 → 21.54 | 65.69 → 34.75 | 128.37 → 108.15 |
| 近景 512 + 64 | 16.91 → 6.70 | 19.02 → 8.05 | 50.83 → 31.70 | 74.32 → 35.94 | 147.27 → 110.43 |
| 远景 4 + 4 | 8.43 → 6.12 | 9.30 → 7.15 | 63.72 → 39.54 | 106.21 → 47.87 | 116.68 → 104.45 |
| 远景 32 + 16 | 9.18 → 7.23 | 10.40 → 7.97 | 46.61 → 21.66 | 108.56 → 48.66 | 118.54 → 105.06 |
| 远景 128 + 32 | 12.29 → 8.51 | 13.70 → 10.40 | 47.74 → 24.99 | 70.51 → 39.71 | 134.65 → 111.31 |
| 远景 512 + 64 | 24.11 → 11.09 | 25.97 → 14.20 | 53.76 → 34.39 | 76.31 → 38.44 | 149.85 → 109.28 |

[分组汇总](../../build_qa/grab-fast-1225/comparison.csv)、[按区域细分](../../build_qa/grab-fast-1225/zones.csv)、[全部原始数据索引](../../build_qa/grab-fast-1225/runs.csv)。索引中的路径相对其所在目录。每轮目录中的 steps.csv 记录逐次重绘，edges.csv 记录抓取、提交、位移及响应时间。

## 变更和验证方法

- [2D 线框缓存](../../apps/desktop/map_editor.cpp#L4915)对至少 128 个固体的选区复用移动图层。每个视图预留 64 个逻辑像素，越界、平移或缩放后重建。缓存层随屏幕像素移动，显示位置可能有不足一个像素的取整差异，提交仍使用原始地图坐标计算。点标记和文字保持独立绘制。单视图超过 2,097,152 个物理像素或不满足绘制条件时回到原路径。
- [视口绘制](../../apps/desktop/editor_render.cpp#L2157)按段处理 Vulkan 面数据，再依照原顺序提交。[重叠面](../../apps/desktop/coplanar_faces.h#L260)按受影响的固体数量划分，避免相邻门都落在一个任务里。动态透明固体仍走原合成路径。
- [放下](../../apps/desktop/map_editor.cpp#L2072)时，地图视图包含至少 1,024 个固体且选区包含 1 至 2,047 个固体时，使用已有后台校验和单次撤销机制。后台任务保留最后的移动场景，并在符合条件时并行准备三个正交视图的投影。等待时可按 Esc 取消。纯点实体提交和超大选区原有的批量提交方式保持不变。
- 诊断轮用 [优化前日志](../../build_qa/grab-fast-1225/traceBefore/stderr.log)定位 2D 背景重复绘制、同步提交和整张地图重绘。调整后[诊断日志](../../build_qa/grab-fast-1225/trace3/stderr.log)可见投影准备进入工作线程。中间样本和截图轮不计入正式结果。
- 窗口 1920 × 1040，100% 缩放，四视图，3D 控件 660 × 372，水平视角 90°，网格 16。编辑器加载 848 个实体记录、4,363 个固体、175 个点对象和 38 个模型实例。仅在独立工作区加载原 MAP 与三个 WAD 的副本，随图模型目录只读。见[输入清单](../../build_qa/grab-fast-1225/input.csv)和[结束校验](../../build_qa/grab-fast-1225/verified.csv)。
- 按 [上轮场景](arte-grab-1224.md)固定 #455 门和 #636 模型两个区域的[选区](../../build_qa/grab-fast-1225/preNear/selection.csv)。每档混选世界固体、实体固体与点实体，数量按固体块和点实体分别统计。近景和按选区中心取景的远景都执行左右移动、转向、滚轮推拉、再按 G 放下和撤销。远景可能有墙遮挡，近景可能有物体移出画面。另有[近景取证](../../build_qa/grab-fast-1225/evidence/all636.png)。
- 两版各三轮近景和三轮远景，按版本交替运行。每区域每档先预热 16 步，再取 160 步。每版 7,680 步混选、1,920 步空选区相机对照、48 次提交和撤销。前一版第一轮用本轮修改前的新构建，另两轮复用[上轮同一源码的独立测试程序](../../build_qa/arte-grab-1224/gams_ui_tests.exe)，[二进制校验](../../build_qa/grab-fast-1225/oldBinary.csv)已保留。[同一 GoogleTest 脚本](../../build_qa/grab-fast-1225/arte.cpp)驱动两个版本，检查移动过程中不写草稿、放下后只增加一个修订、整组位移一致、单次撤销恢复原始字节。
- [比较脚本](../../build_qa/grab-fast-1225/compare.ps1)逐轮校验 Vulkan 设备、选区清单、视点、最终位移和重绘次数。每次混选采样都记录 3D 与顶视图重绘。重绘间隔取连续两次 3D Paint 事件起点的差值，P95 取排序后第 95 百分位向上取整的秩。G 混选使用 Vulkan 回读合成。测量不包含显示器实际呈现和物理输入延迟。未验证用户当前未保存的修改、其他硬件、长期内存变化、极端缩放和大于本次上限的组合。未启动游戏、编译地图或运行全量回归。

## 复现

[构建脚本](../../build_qa/grab-fast-1225/build.cmd)使用[专项配置](../../build_qa/grab-fast-1225/focus.cmake)，[构建记录](../../build_qa/grab-fast-1225/finalBuild.log)中有原有变量遮蔽等编译警告。用[验证脚本](../../build_qa/grab-fast-1225/check.ps1)在 [100%](../../build_qa/grab-fast-1225/final100/result.log) 和 [150%](../../build_qa/grab-fast-1225/final150/result.log) 各通过 14 项专项测试。覆盖线框复用、移出后返回、等待时取消、提交和撤销、Vulkan 高亮清除、动态透明绘制顺序和重叠面与全量重建一致。

在项目根目录执行以下 PowerShell 命令。比较脚本读取已保留的正式结果。另行采样请用新目录名。[运行脚本](../../build_qa/grab-fast-1225/run.ps1)会按清单校验地图和 WAD，文件内容变化时停止。

```powershell
$b = 'build_qa/grab-fast-1225'
& "$b/compare.ps1"
& "$b/build.cmd"
& "$b/check.ps1" -Tag checkAgain -Scale 1 -Filter 'Grab3D.*:MoveAxes.CompoundDoorMovesAsOneSelectionAndClearsAllGuides:DoorPreview.CameraClickHighlightsAllFourPanesWithoutEditing:ViewPerformance.VulkanStreamedSelectionPreservesAnimatedAndTransparentBrushOrder:ViewPerformance.GrabbedGroupKeepsSameCutsAsColdProjection:ViewPerformance.VulkanParallelOverlapPreservesCutsAcrossWorkerBoundaries:ViewPerformance.VulkanMovingSolidsRetainDistantOverlapCuts:ViewPerformance.VulkanMovingSolidsInGroupedLeavesMatchSingleLeaves-Grab3D.StressLiveMovement'
$env:ARTE_WIDE = $null
& "$b/run.ps1" -Tag rerunNear -Samples 160
$env:ARTE_WIDE = 1
& "$b/run.ps1" -Tag rerunWide -Samples 160
```

## 清理核验

保留本轮测试版、依赖、测试源码、脚本、日志、截图、原始测量与报告。按[本轮清单](../../build_qa/grab-fast-1225/cleanup.csv)逐项核对路径与占用，清理 MAP 和 WAD 副本、旧测试程序临时副本、编译中间文件与缓存等 459 个文件，按文件长度合计 508,555,489 字节（约 485 MiB），无跳过项。[清理后启动检查](../../build_qa/grab-fast-1225/post-clean.log)退出码 0。复核报告链接、原始数据索引和 Git 差异，`git diff --check` 通过。
