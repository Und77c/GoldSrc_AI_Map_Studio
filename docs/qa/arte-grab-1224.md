# arte_drift.map 实图 G 混选移动专项

2026-12-24 至 25，Windows x64，开发工作区 `7db42e6` 加[原有改动](../../build_qa/arte-grab-1224/baseline.txt)。仅测试 G 移动，未改产品代码或当前主程序，未运行全量回归、编译地图、启动游戏或打包。

## 实测结论

- 连续转向和滚轮调距时，4 固体加 4 点实体、32 加 16、128 加 32 三档共 5,760 个 3D 重绘间隔均小于 16.67 ms，最慢 15.14 ms。按 60 Hz 的时间预算评估，这些样本未显示持续卡顿。
- 512 加 64 时近景 960 个间隔中有 285 个超过 16.67 ms（29.7%），远景 960 个全部超出。远景中位数约 23 至 24 ms，最大 31.58 ms。这一档会影响连续移动的流畅度。
- 更容易感觉到的停顿在进入与放下。48 次按 G 到处理完首次刷新用时 37.01 至 68.36 ms。放下到编辑完成并处理刷新用时 112.66 至 155.96 ms，其中包含异步处理。远景用 1 ms 精确定时器测得放下过程中最长一次未响应间隔在 66.49 至 115.05 ms 之间，见下表。
- 所有 48 次移动都检查了选中固体和点实体的位移一致性、单次提交和一次撤销恢复原字节。连续移动中草稿版本未变化。原文件与测试副本在结束时均符合[初始 SHA-256](../../build_qa/arte-grab-1224/input.csv)，见[复核结果](../../build_qa/arte-grab-1224/verified.csv)。

## 连续移动

每格为 3D 重绘间隔的中位数 / P95，单位 ms，P95 表示 95% 的间隔不超过该值。每格 480 个样本。

| 固体 + 点实体 | 门区近景 | 模型区近景 | 门组选区远景 | 模型组选区远景 |
| --- | ---: | ---: | ---: | ---: |
| 4 + 4 | 3.32 / 3.95 | 2.35 / 2.64 | 7.96 / 9.08 | 7.95 / 9.02 |
| 32 + 16 | 3.99 / 4.58 | 3.11 / 3.58 | 8.87 / 10.02 | 9.35 / 10.61 |
| 128 + 32 | 6.39 / 7.31 | 5.25 / 5.89 | 12.55 / 13.87 | 11.40 / 12.33 |
| 512 + 64 | 15.30 / 17.00 | 16.67 / 18.40 | 23.12 / 25.45 | 23.99 / 25.95 |

[近景汇总](../../build_qa/arte-grab-1224/near.csv)、[远景汇总](../../build_qa/arte-grab-1224/wide.csv)、[完整统计](../../build_qa/arte-grab-1224/numbers.txt)。每个混选步骤都观察到相机和顶视图重绘。未混选时另记录了 1,920 次近景相机移动，Vulkan 直接呈现。G 混选时均走 Vulkan 回读合成，顶视图也在重绘，二者的耗时不能直接相减来归因。

## 放下时的短暂停顿

每档远景共 6 次。定时器从第二次按 G 前开始，记录界面线程两次响应之间的最长间隔，包含首尾区间。该指标近似反映界面忙碌时间，受系统调度影响。总完成时间还含等待后台操作、处理刷新等时间。

| 固体 + 点实体 | 最长未响应间隔的中位数 | 最长未响应间隔范围 | 完成耗时范围 |
| --- | ---: | ---: | ---: |
| 4 + 4 | 106.62 | 104.59～110.76 | 114.24～121.34 |
| 32 + 16 | 108.15 | 104.90～115.05 | 114.72～125.61 |
| 128 + 32 | 70.22 | 66.49～75.49 | 129.19～139.86 |
| 512 + 64 | 77.43 | 74.74～78.10 | 146.27～155.96 |

代码核对见 [MapEditor::transformSelection](../../apps/desktop/map_editor.cpp#L14002)。这张地图上少于 128 个固体时使用同步提交，达到 128 后使用后台任务，与记录中的 async 标记吻合。建议先分析放下时主线程上的草稿更新和四视图重绘，再定位大选区动态绘制开销。各环节的独立耗时和优化收益尚未验证。这里测试的是未编译 MAP 的编辑视图，不使用 BSP 的 PVS，未发现需要调整地图 HINT 或 VIS 的依据。

## 条件与边界

- AMD Ryzen 5 5600X、NVIDIA GeForce RTX 5070、Qt 6.8.1、MSVC 2022 Release、Vulkan。窗口 1920 × 1040，四视图，相机子窗口 660 × 372，100% 缩放，网格 16。读取 `F:/Download/arte_drift/src/arte_drift.map` 的独立副本。随图 3 个 WAD 无加载警告，模型目录只读使用。编辑器读到 848 个实体记录、4,363 个固体（遗漏 0）、175 个点对象，识别 38 个模型实例。未加载独立 SPR 实例。[加载记录](../../build_qa/arte-grab-1224/a/stderr.log)和[渲染器记录](../../build_qa/arte-grab-1224/a/result.xml)。
- 使用编辑器选区接口固定[成员列表](../../build_qa/arte-grab-1224/a/selection.csv)，每档含一个世界固体、其他实体固体及有 origin 的点实体。按距 #455 门或 #636 模型的距离选取，排除 HINT 固体。按固体逐块计数，可能只选取实体中的部分固体。门区最大档含 123 个非世界固体所属实体，其中 41 个门，另含 64 个点实体。模型区最大档含 44 个非世界固体所属实体及 64 个点实体，其中 11 个带模型。六轮成员列表相同。
- 近景相机基点分别为 (-1938,330,442) 和 (-44,970,1332)，水平视角 90°。远景按选区包围盒中心取景，距离为对角线的 1.38 倍，朝向 90°、俯仰 -60°。近景中选区可能移出画面，远景仍有地图外墙遮挡，未保证所有对象的表面同时可见。独立取证截图见[门区](../../build_qa/arte-grab-1224/pilot2/view455-0.png)、[模型区](../../build_qa/arte-grab-1224/pilot2/view636-0.png)、[近景混选](../../build_qa/arte-grab-1224/pilot2/all636.png)、[远景混选](../../build_qa/arte-grab-1224/overview/view455-128.png)和[大选区](../../build_qa/arte-grab-1224/overview/view636-512.png)。
- 通过 Qt 发送 G、滚轮和再次按 G 放下，循环设置相机横移、偏航及俯仰。每档先预热 16 次，再连续 160 次，不限速。2 个区域 × 2 种取景 × 4 档 × 3 轮 × 160 = 7,680 个混选样本。采用 3D 控件 Paint 事件起点之间的时间，P95 用排序后向上取整的秩。实测不等同于显示器帧率或硬件输入延迟。未覆盖未保存的编辑内容、其他硬件、不同窗口布局、游戏运行和长期内存变化。

## 复现与证据

[测试构建](../../build_qa/arte-grab-1224/build.cmd)、[CMake 专项配置](../../build_qa/arte-grab-1224/focus.cmake)、[早期近景源码](../../build_qa/arte-grab-1224/near.cpp)、[增加远景和定时器后的源码](../../build_qa/arte-grab-1224/arte.cpp)、[执行脚本](../../build_qa/arte-grab-1224/run.ps1)、[统计](../../build_qa/arte-grab-1224/stats.ps1)、[按轮汇总](../../build_qa/arte-grab-1224/summarize.ps1)。第一次隐藏窗口预试[未确认渲染器](../../build_qa/arte-grab-1224/pilot/result.log)，改为前台运行并检查 Vulkan 后通过。预试和截图轮均不计入正式统计。正式轮不截图。

| 轮次 | GoogleTest | 重绘间隔 | 按 G 和放下 |
| --- | --- | --- | --- |
| 近景 1 | [结果](../../build_qa/arte-grab-1224/a/result.xml) | [数据](../../build_qa/arte-grab-1224/a/steps.csv) | [数据](../../build_qa/arte-grab-1224/a/edges.csv) |
| 近景 2 | [结果](../../build_qa/arte-grab-1224/b/result.xml) | [数据](../../build_qa/arte-grab-1224/b/steps.csv) | [数据](../../build_qa/arte-grab-1224/b/edges.csv) |
| 近景 3 | [结果](../../build_qa/arte-grab-1224/c/result.xml) | [数据](../../build_qa/arte-grab-1224/c/steps.csv) | [数据](../../build_qa/arte-grab-1224/c/edges.csv) |
| 远景 1 | [结果](../../build_qa/arte-grab-1224/wide1/result.xml) | [数据](../../build_qa/arte-grab-1224/wide1/steps.csv) | [数据](../../build_qa/arte-grab-1224/wide1/edges.csv) |
| 远景 2 | [结果](../../build_qa/arte-grab-1224/wide2/result.xml) | [数据](../../build_qa/arte-grab-1224/wide2/steps.csv) | [数据](../../build_qa/arte-grab-1224/wide2/edges.csv) |
| 远景 3 | [结果](../../build_qa/arte-grab-1224/wide3/result.xml) | [数据](../../build_qa/arte-grab-1224/wide3/steps.csv) | [数据](../../build_qa/arte-grab-1224/wide3/edges.csv) |

项目根目录 PowerShell 复跑示例，使用新输出目录。最终测试程序在两种取景下均可记录放下时的定时器间隔，原始近景轮尚未加入该计时。

```powershell
$b = 'build_qa/arte-grab-1224'
& "$b/build.cmd"
$env:ARTE_WIDE = $null
foreach ($tag in 'n1','n2','n3') { & "$b/run.ps1" -Tag $tag -Samples 160 }
$env:ARTE_WIDE = 1
foreach ($tag in 'w1','w2','w3') { & "$b/run.ps1" -Tag $tag -Samples 160 }
& "$b/stats.ps1" -Tags n1,n2,n3
& "$b/stats.ps1" -Tags w1,w2,w3
```

## 清理核验

按[清单](../../build_qa/arte-grab-1224/cleanup.csv)逐项确认路径和占用后删除本轮 MAP 与 WAD 副本、编译中间件和缓存等 435 个文件，文件长度合计 497,282,173 字节（474.25 MiB），无跳过。保留专项测试程序、运行依赖、源码、脚本、报告、截图及原始数据。清理后复查链接和 Git 状态，`git diff --check` 通过，工作区仅新增本报告的状态条目。
