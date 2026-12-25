# 目标连线与二维实体名

## 测试条件

2026-12-20，基于 8d95164 和工作区原有改动，开始时 82 个已跟踪文件有修改、53 个未跟踪条目，无暂存差异。Windows x64、MSVC 2022、Qt 6.8.1、CMake、Ninja、Release、GoogleTest。旧版和新版分别使用 build_qa/links 和 build_qa/links-qa。只测合成数据，未启动游戏，未打包或发布。

合成 MAP 放置 513 个来源和 513 个同名目标，共 263,169 种有效连接。窗口 1440 × 900，自动框选全图，顶视图缩放 4.2041%。交替点击最后一个来源和最后一个目标共 30 次。每次检查命中的实体编号，分别计时同步鼠标按下到释放，以及随后的顶视图 grab 和图像转换。统计按最近秩取中位数和 P95。未测硬件输入到显示器上屏的延迟。

## 旧版复现

运行 [build.cmd](../../build_qa/links/build.cmd) 和 [measure.ps1 before](../../build_qa/links/measure.ps1)。[新增测试在旧版失败](../../build_qa/links/before.log)，缩小时实体名仍可见，选中时没有方向高亮。[截图](../../build_qa/links/before.csv.0.png)可见交叉绿线遮住大块区域。[30 次测量](../../build_qa/links/before.csv)中点选中位数与 P95 分别是 0.6352 和 0.8286 ms，顶视图重绘分别是 73.964 和 76.7763 ms。

## 新版实测

[第一次](../../build_qa/links-qa/dense.csv)和[第二次](../../build_qa/links-qa/verify.csv)各 30 次点选。单位为毫秒。

| 指标 | 旧版 | 新版 | 新版复测 |
| --- | ---: | ---: | ---: |
| 点选中位数 | 0.6352 | 0.5103 | 0.4990 |
| 点选 P95 | 0.8286 | 0.6016 | 0.6416 |
| 选中后顶视图重绘中位数 | 73.9640 | 3.7277 | 3.7069 |
| 选中后顶视图重绘 P95 | 76.7763 | 4.0716 | 3.9809 |

旧版选中后仍画总览，最多 8,192 条。新版在同一场景中只画选中实体直接关联的 513 条，4.2041% 缩放下跳过文字布局。这是两项改动合计的效果。总览和单次选择各保留 8,192 条上限。选中时单独查询完整的来源和目标索引，优先显示发出的连接。初次启用连线的单次耗时分别为旧版 13.0486、新版 [2.8140](../../build_qa/links-qa/dense.log) 和 [4.9827](../../build_qa/links-qa/verify.log) ms，样本少，仅作记录。

[顶视图](../../build_qa/links-qa/topView.png)和[透视图](../../build_qa/links-qa/cameraView.png)中，选中中间实体后，金色箭头指向目标，蓝色箭头从触发来源指向选中实体。空选时恢复[绿色总览](../../build_qa/links-qa/dense.csv.overview.png)。第一次实现中密集箭头会连成色块，于是二维视图在超过 64 条时将线段透明度统一混合，保留端点，邻近箭头共用方向提示。查看[选中来源](../../build_qa/links-qa/dense.csv.0.png)和[选中目标](../../build_qa/links-qa/dense.csv.1.png)。

在三个二维视图分别比较开启与关闭实体名的截图。缩小后文字差异为零，放大后文字对比度逐步增加，设为 0 后即使缩到最小也能看到名字。顶视图示例包括[缩小](../../build_qa/links-qa/topView-far.png)、[过渡](../../build_qa/links-qa/topView-medium.png)和[放大](../../build_qa/links-qa/topView-near.png)。

[主要回归 19/19](../../build_qa/links-qa/regress.log)及[扩展回归 15/15](../../build_qa/links-qa/extra.log)通过。覆盖单选和开关、四视图、远近端交换箭头方向、墙体遮挡、缩放、模型与网格缓存、语言资源、WASD 和 BSP。旧 OpenGL 设置下 MAP 和 F5 实测仍使用 Vulkan、RTX 5070。测试目录没有 OpenGL 模块。未测真实地图、x86 或高分屏。没有根据重绘计时推算游戏帧率。

## 复测

在项目根目录运行，使用[构建脚本](../../build_qa/links-qa/build.cmd)、[测量脚本](../../build_qa/links-qa/measure.ps1)和[回归脚本](../../build_qa/links-qa/regress.ps1)。CSV 仅允许新建，复测时使用未占用的标签。保留[当前测试版（已清理）](refine-1224.md#archive-links-qa)。

```powershell
$qa = 'build_qa/links-qa'
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:TEMP = "$pwd/$qa/tmp"
$env:TMP = $env:TEMP
& "$qa/build.cmd"
& "$qa/measure.ps1" repeat1
& "$qa/regress.ps1" repeat1-tests
& "$qa/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacy*:EditorLayoutTest.VulkanWorldWalk*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.GridWirePose*:EditorLayoutTest.LargeModelGrid*:EditorLayoutTest.ModelDragKeeps*:EditorLayoutTest.ModelSettingsDraw*:EditorLayoutTest.MapToolPictograms*:EditorLayoutTest.DefaultToolbars*:EditorLayoutTest.ClassicCommandBar*:EditorLayoutTest.TexturedCameraKeeps*'
```

## 清理核验

后续复查时，编译服务已退出。[暂留的 11 个 DLL](../../build_qa/links/cache-cleanup.csv)已按原清单逐项核对并移除，另释放 2,242,352 字节。

核对[旧版生成清单](../../build_qa/links/manifest.csv)、[新版生成清单](../../build_qa/links-qa/manifest.csv)以及[旧版删除记录](../../build_qa/links/cleanup.csv)、[新版删除记录](../../build_qa/links-qa/cleanup.csv)。沿普通路径逐项删除本轮旧版测试副本、编译中间文件和缓存，共 943 个文件，复查均已移除，按长度合计 1,153,687,610 字节。保留当前测试版、依赖和报告数据。编译服务仍加载 build_qa/links/tmp/VBCSCompiler 中的 11 个分析器 DLL，合计 2,242,352 字节，暂留且不计入清理量。Git 差异检查通过，无暂存改动。
