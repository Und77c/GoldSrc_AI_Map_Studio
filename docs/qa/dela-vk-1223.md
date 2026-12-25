# arte_dela 的 Vulkan 模型贴图专项 · 2026-12-23

[Windows x64 测试版（已清理）](refine-1224.md#archive-dela-vk-1223) · [文件哈希](../../build_qa/dela-vk-1223/hashes-final.csv) · [汇总数据](../../build_qa/dela-vk-1223/results.txt) · [专项测试](../../build_qa/dela-vk-1223/test-full.log) · [启动检查](../../build_qa/dela-vk-1223/smoke.log)

## 实测结论

在 RTX 5070 上，固定路线每秒完成的带阴影纹理画面从 3.03 增至 103.58。计时包含同一视角补齐全部贴图的每次渲染，补绘不重复计帧。离屏计时不包含 Qt 调度、显示器刷新等待、文件读取、解析和资源准备。录屏从已打开的视口开始，未记录相机轨迹，本次使用可重复的测试路线。

|完整画面，按每版 3 次启动汇总|原工作区|新版一次上传|新版按编辑器预算分批上传|
|---|---:|---:|---:|
|24 个移动视点 × 3，FPS|3.03|79.40|103.58|
|每视点渲染中位数，毫秒|331.85|9.34|8.51|
|P95，毫秒|447.50|42.50|26.21|
|最大，毫秒|467.55|76.01|53.44|
|移动视点平均贴图上传，MiB|241.93|6.31|6.31|
|固定出生点重绘 9 次，平均上传 MiB|241.87|0|0|
|首次完整画面中位数，毫秒|875.35|551.39|554.28|
|首次完整画面总上传，MiB|433.44|282.44|282.44|

分帧版首次绘制的中位数为 372.05 毫秒，累计 9 次绘制后贴图齐全。初次单帧总上传最高 34.44 MiB，含世界贴图等其他内容。移动时最多补绘两次。首次去新区域仍有短暂停顿。三轮移动分别为 103.30、104.64、102.83 FPS。按总画面数除以渲染总秒数计算，P95 用升序向上取整。新版资源准备另测约 1 秒，未做开图总时长对照。

[原版第 1 轮](../../build_qa/dela-vk-1223/base1.csv) · [新版完整上传](../../build_qa/dela-vk-1223/full1.csv) · [新版分批](../../build_qa/dela-vk-1223/refine1.csv) · [设备与资源](../../build_qa/dela-vk-1223/refine1.log)。同目录各组后缀 1 至 3。每轮 1 张初始画面、3 张静止画面、24 张移动画面。每组 84 张最终画面的 SHA-256 和可见模型实例数逐一相同。首次试测 pilot 只调整缓存和剔除，58.19 FPS。增加索引色原生上传后的 B 组为 79.69 FPS，扩充测量字段后重测为上表的 full 组，测试版主程序哈希一致。

## 编辑器窗口交叉检查

[Qt 窗口测试程序源码](../../build_qa/dela-vk-1223/ui.cpp)以隔离配置设置旧 OpenGL 选项，日志确认 [原版](../../build_qa/dela-vk-1223/windowA1.log) 和 [新版](../../build_qa/dela-vk-1223/windowB1.log) 实际均为 Vulkan。启用实体透明度和工具贴图透明度。通过 Windows Qt 平台创建不展示到桌面的窗口，关闭直显、动画、节能、限帧及超采样。等待 1.2 秒并静止重绘 4 次，然后每次启动连续走两遍相同路线。每次都检查取得了新的上传统计、671×368 渲染尺寸和离屏路径。视场角 85°，独立渲染专项用默认焦距 0.68。两组数据各自前后比较。

|测试项|原版|新版|
|---|---:|---:|
|设定视角到同步重绘返回，中位数 / P95，144 次，毫秒|300.43 / 433.77|1.91 / 11.26|
|第一次路线的单帧平均上传，72 帧，MiB|241.97|3.29|
|第二次路线的单帧平均上传，72 帧，MiB|241.97|0|
|点选事件返回，中位数 / P95，24 次，毫秒|1.75 / 2.65|1.61 / 2.42|

[窗口 A](../../build_qa/dela-vk-1223/windowA1.csv) 和 [窗口 B](../../build_qa/dela-vk-1223/windowB1.csv) 每帧只计一次同步重绘，可能包含未补完贴图的画面。后续 8 次点选 × 3 轮的选中实体编号全部一致。点选数据仅涵盖 Qt 鼠标事件返回。没有测显示器实显帧率、端到端输入延迟或真实键鼠操作。未开透明度的探索组 ua 缓存多出约 68 MiB，未混入对照。

## 原因和实现

- 录屏及复测为 MAP 编辑视图。2,571 个固体、132 个点实体、53 个模型实例，7 条模型引用无法解析。原版 256 MiB 的大缓存容不下约 578 MiB 贴图。下一帧清理又重新上传模型材质，甚至视野外的模型也先准备贴图。静止时同样发生。按照 [HINT 与 VIS 排查](hint-vis.md) 核对过这里的渲染路径，MAP 不读取 BSP 叶区 PVS，没有可针对的 VIS 切分证据。没有改图、补 WAD 或改编译参数。
- WalkGpu 在展开首次模型三角形之前，按当前骨骼姿势与实例变换保守判断视野，保留后续精确判断。用弱引用校验最多 4,096 项边界缓存。淘汰材质时核查常驻模型批次的全部贴图编号，避免无关贴图和光照清理导致模型重建。
- 64 位大缓存使用 Vulkan 最大本地堆的可用预算，减 1 GiB 后取三分之一，限制在 256 MiB 至 2 GiB。未知预算与 32 位沿用旧限制。关闭大缓存或设备不满足大堆要求时为 128 MiB。保留原精灵和光照预取限制。索引色贴图转入可直接上传的 ARGB32 路径。
- MAP 编辑器普通纹理和带阴影纹理模式每帧给新模型贴图约 32 MiB。首张大图和含透明通道的贴图可超过该值。未完成的普通表面暂时使用实色，保留网格和深度，自动安排重绘。连续 32 次仍未完成就一次补齐，避免持续刷新。F5 与 BSP 不启用分帧显示。

## 清理核验

保留测试版、依赖、测试源码、脚本、日志和逐帧数据。按[逐文件清单](../../build_qa/dela-vk-1223/cleanup.csv)检查路径、链接和占用，清理实图副本、临时源码副本、目标文件、构建缓存和重复输出。[复核结果](../../build_qa/dela-vk-1223/removed.txt)为 439 个文件，共 494,424,334 字节（471.52 MiB，按已删除文件长度合计）。清理前后启动检查均返回 0。重新计算汇总一致，Git 差异检查通过，未暂存。

## 条件与复现

以 7db42e6 加[原工作区差异](../../build_qa/dela-vk-1223/before.diff)为基线，含 40 个已有修改，另有 8 个未跟踪文档，[原始状态](../../build_qa/dela-vk-1223/status.txt)。x64 MSVC 19.44，Qt 6.8.1，Release /O2，关闭 QA Trace 和对照后端。先测 A 再测 B，各 3 个独立进程。仅按用户要求对指定真实地图做只读测量，编辑器使用项目内副本。[原始地图哈希](../../build_qa/dela-vk-1223/map-before.csv) 和 [结束时原件与副本哈希](../../build_qa/dela-vk-1223/map-after.csv) 一致。未运行全量回归、x86 或其他硬件测试，未启动游戏、HLDS 或编译地图，未打包发布。

在项目根目录用 PowerShell 执行。脚本固定本机模型根目录、两个随图 WAD 及 halflife.wad。测试输出文件须用新前缀。复测窗口前创建同字节测试副本。脚本和日志保留在本地 QA 目录。

```powershell
$b = 'build_qa/dela-vk-1223'
& "$b/build.cmd"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:TEMP = "$pwd/$b/tmp"
$env:TMP = $env:TEMP
& "$b/gams_ui_tests.exe" '--gtest_filter=VulkanModelCache.*:VulkanLifetime.PressureEvictsUnusedTexturesBeforeReuploadingVisibleOnes:VulkanLifetime.DiscardDocumentReleasesPendingAndRenderedTextures:Hardware/BrushRendererTest.VisibleStudioTrianglesSurviveClippedOriginAndPoseChanges/Vulkan:Hardware/BrushRendererTest.OpaqueModelInstancesShareDepthAndReturnVisibleEntityIds/Vulkan-VulkanModelCache.LocalShadedRoute'
$env:GAMS_MODEL_PROGRESSIVE = '0'
& "$b/route.ps1" repeatFull 3
$env:GAMS_MODEL_PROGRESSIVE = '1'
& "$b/route.ps1" repeatRefine 3
[IO.File]::Copy('F:/Download/arte_dela/src/arte_dela.map',"$pwd/$b/arte_dela.map", $false)
& "$b/ui.ps1" repeatWindow 3
python "$b/metrics.py"
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

[构建命令](../../build_qa/dela-vk-1223/build.cmd) · [路线环境](../../build_qa/dela-vk-1223/route.ps1) · [窗口环境](../../build_qa/dela-vk-1223/ui.ps1) · [原始组汇总脚本](../../build_qa/dela-vk-1223/metrics.py)。基线使用当时的工作区构建，窗口补测通过独立副本恢复相同源码。初次 Qt offscreen 平台无法建立 Vulkan，改用 windows 平台的离屏渲染。基线副本构建时重复包含同一头文件的问题已在 QA 目录内修正。两项合成测试在[改动前失败](../../build_qa/dela-vk-1223/red.log)，修改后 9 项均通过。未检测到随测试版部署的 OpenGL 模块。
