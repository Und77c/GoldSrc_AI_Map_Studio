# Vulkan 多选抓取与局部更新 · 2026-12-25

[Windows x64 测试版](../../build_qa/grab-local-1225/gams.exe) · [22 项专项测试](../../build_qa/grab-local-1225/final.log) · [统计](../../build_qa/grab-local-1225/summary.txt) · [画面和设备核对](../../build_qa/grab-local-1225/verified.txt)

## 实测

在包含 8,192 个固定固体和 256 个被抓取固体的合成 MAP 中，用 G 抓取整组、滚轮移动、Enter 放下并撤销。表内为每版的样本数与耗时，单位为毫秒。P95 按升序取第 ⌈0.95 N⌉ 项。

|操作|每版样本|原中位数|新中位数|原 P95|新 P95|
|---|---:|---:|---:|---:|---:|
|点选事件返回|24|0.536|0.493|0.684|0.602|
|按 G 至处理完刷新|24|22.04|14.07|24.92|14.63|
|移动一步含处理更新|576|4.81|2.86|8.78|3.68|
|移动期间 3D 重绘起点间隔|576|4.82|2.85|6.62|3.61|
|放下期间最长界面响应间隔|24|33.44|9.99|36.02|14.66|
|放下至后台完成并刷新|24|92.48|71.42|95.76|74.53|

按 G、移动重绘间隔和放下停顿的中位数分别缩短 36.2%、40.9% 和 70.1%。按 G 及放下停顿超过 16.67 ms 的次数均由 24/24 降至 0/24，新版最大分别 15.71 和 14.84 ms。放下仍要等待后台校验和发布结果。点选改变量不足 0.05 ms，未单独证明有稳定收益。

### 测量条件

- 起点为 main 的 cdc7f4cd69f54e43f2f52eaa5c4707f1b2e1481f 加原有工作区。已有 22 个未暂存修改、5 个未跟踪文件，暂存为空。[初始清单及差异统计](../../build_qa/grab-local-1225/baseline.txt)保留原有改动。仅在独立 build_qa/grab-local-1225 下构建。Windows x64、MSVC 2022、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest，Ryzen 5 5600X、32 GB、RTX 5070。
- A 为改动前加计时测试，B 为本轮实现。相同窗口 1480 × 920，100% 缩放，纹理模式，四视图，实测 3D 视口 445 × 319。每组 XML 均核对 Vulkan 和设备名。使用隔离配置关闭鼠标转向。点选时视点 (3,-321,3)，抓取时 (-1,-321,-1)，朝向 +Y。每进程预热一次，再执行 6 次。按 AB、BA、AB、BA 的顺序各启动四次。每次 24 步，滚轮每 4 步反向，网格 16，再推远 32 单位并放下。逐个核对 256 个固体的 Y 下界由 -8 变为 24，断言仅产生一次修订，撤销后 MAP 原始字节一致。
- 点选统计 QTest 鼠标事件返回。移动统计输入与 Qt 更新、相邻 Paint 起点间隔，每步可能触发额外重绘。放下时用 1 ms 精确定时器采样，取按键到完成刷新间的最大响应间隔，含两端。移动期间两版均使用 Vulkan 回读合成。未测物理输入至显示器发光的延迟或实际显示 FPS。
- [原始数据目录](../../build_qa/grab-local-1225/)中 a1 至 a4 和 b1 至 b4 各保留 group.csv、held.png、dropped.png、同名日志及 XML。两种状态的三维图分别跨八组哈希一致。二维改动前后另测 100% 和 150% 缩放，两组的顶、前、侧视图和两张三维图在各自缩放下逐字节一致。高缩放只做功能对照。

## 原因与改动

1. [原版最小复现](../../build_qa/grab-local-1225/red.log)中，在 4,100 个固体里只移动两个相邻方块，WalkGpu::State::reuseWorldLayout 遇到第二个变化就放弃局部更新，重建一次、上传 262,144 字节。现逐个核对使用者、绘制属性、材质、三角形数量、顶点范围和缓冲边界。全部通过后一次覆盖连续顶点，保留原有纹理槽、选区范围、可见性包围盒扩展和页失效逻辑。移动和还原均只传 4,320 字节，重建 0 次。再次绘制上传 0 字节。
2. MapViewport::paintEvent 原本对多固体抓取关闭静态缓存。现在平面色、纹理和阴影模式可尝试更新已驻留网格。最多连续 512 个变动固体，包含共面裁切受影响的邻居。无缓存、非连续、材质或拓扑变化等不兼容预览按原有方式逐帧绘制。512 和 513 的边界、间隔选区与材质改变均同独立渲染器比较。普通单体、线框与追加几何仍使用各自的校验路径。
3. MapViewport::startGrab 对连续选区直接移除背景中的对应区间。drawGridScene 在已有的不透明分层绘制中合批处理同色背景方框和中心标记，跳过无需计算的标签范围。不同颜色或其他笔画会先结束本批，顶点显示沿用原绘制方式。
4. [原版](../../build_qa/grab-local-1225/diag-before.log)和[新版](../../build_qa/grab-local-1225/diag-gams_ui_tests.log)另开帧日志各跑一次，视口均为 440 × 312。移动期间典型单帧几何上传从 5,304,960 降至 552,960 字节。包含预热、放下和撤销的整段重建计数 15 → 1。该诊断不计入正式耗时。
5. [最终 XML](../../build_qa/grab-local-1225/final.xml)中 22/22 通过，涵盖混选、取消、连续抓取、撤销、材质、共面裁切、透明工具面和旧 OpenGL 设置下 MAP 与 F5 的 Vulkan 路径。[测试程序启动](../../build_qa/grab-local-1225/smoke-utf8.txt)退出码 0，测试目录未发现 OpenGL 模块。

## 复现

在项目根目录用 PowerShell 运行。测试脚本使用隔离的临时目录。专项构建脚本与 [CMake 源文件清单](../../build_qa/grab-local-1225/focus.cmake)保留在同目录，显式列出引用 editor_render.h 的编译单元以确保重编。

```powershell
$d='build_qa/grab-local-1225'
New-Item -ItemType Directory -Force "$d/tmp" | Out-Null
& "$d/build.cmd" gams_ui_tests gams
pwsh -NoProfile -File "$d/test.ps1" repeat (Get-Content "$d/final-filter.txt")
pwsh -NoProfile -File "$d/test.ps1" repeat-ui Grab3D.MeasureGroupTranslation
python "$d/stats.py" a1,a2,a3,a4 b1,b2,b3,b4
python "$d/verify.py"
Start-Process "$d/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

[对照脚本](../../build_qa/grab-local-1225/compare.ps1)需要同目录 before.exe。旧二进制清理后，可在项目下独立 QA 源码副本里反向应用[本轮渲染与专项断言差异](../../build_qa/grab-local-1225/renderer.patch)，保留窗口计时用例，按副本实际路径调整构建脚本并重建 A。使用新输出名以保留本轮数据。额外截图使用 GAMS_GROUP_GRIDS=1，帧诊断使用 GAMS_INTERACTION_TRACE=1，正式计时均关闭。[程序校验值](../../build_qa/grab-local-1225/final-binaries.csv)及编译日志保留。

## 范围

本轮仅测合成数据。没有估算真实地图帧率。未验证真实地图、大范围分散选区的性能、低显存设备、x86、长时间反复移动后的剔除效率和其他编辑工具的整体性能。未运行全量回归、启动游戏、打包或发布。

## 清理

先保留测试日志、XML、统计数据、截图和复现脚本，再按[逐文件清单](../../build_qa/grab-local-1225/cleanup.csv)核对路径和占用，移除本轮两个旧对照程序、编译中间产物与临时缓存。431 个文件均已移除，按文件长度合计释放 544,302,770 字节（519.09 MiB）。保留当前测试版、测试程序和运行依赖。
