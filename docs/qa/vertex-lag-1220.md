# 大选区顶点编辑卡顿

2026-12-20。基线 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 加工作区原有 42 个已改、12 个未跟踪文件，暂存区为空。[初始状态与差异统计](../../build_qa/vertex-lag-1220/baseline.txt)。仅生成 [Windows x64 测试版（已清理）](refine-1224.md#archive-vertex-lag-1220)。

## 现象与原因

用户录屏约 3–9 秒期间选择了 4,363 个固体，随后四个视图才显示密集的顶点。之后能看到顶视图缩放和透视图转向。录屏不能确定鼠标按下的精确时刻，未把这段时间当成实测输入延迟。

合成场景的[首轮追踪](../../build_qa/vertex-lag-1220/base-sample.log)中，切换工具的同步部分耗时 1.012 ms，四个视图分别绘制约 140、131、140、137 ms。原先在 MapViewport 的绘制、点选和框选中遍历可写的 Qt 容器会触发分离，破坏与投影缓存共用的几何数据。新增测试在原版证实了绘制和点选都会触发分离。首轮压力样例按黄色查找标记，缩小时白点完全覆盖了黄点。正式路线改为点击投影后的已知角点。

现在四个视图共享选中固体的顶点和边。屏幕内的密集标记使用透明图层或按位置复用 Qt 方块。早期[试验](../../build_qa/vertex-lag-1220/trial.log)在裁剪边缘有像素差异，已退回 Qt 处理边缘。框选后，原来每次判断都要遍历选中顶点。现在先查相邻单元，再应用各自的距离判断。[桌面说明](../../apps/desktop/README.md#大选区的顶点编辑)

## 实测

Windows x64，MSVC 2022，Qt 6.8.1，Ninja Release，GoogleTest 1.15.2，RTX 5070。每轮在 1600 × 960 窗口加载同一份 4,363 个方块的合成 MAP，框选全图后切到顶点工具。程序回报 Vulkan。100% 缩放时顶视图为 500 × 332。每版三轮，表中为毫秒，P95 为升序第 ⌈0.95 × N⌉ 项。[原版](../../build_qa/vertex-lag-1220/before.log) · [最终版](../../build_qa/vertex-lag-1220/final.log) · [统计与图像对照](../../build_qa/vertex-lag-1220/summary.log)

| 操作 | 每版样本 | 原中位数 | 新中位数 | 原 P95 | 新 P95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 切换工具至处理完首轮界面事件 | 3 | 545.557 | 64.567 | 578.282 | 89.670 |
| 顶视图滚轮缩放及抓图 | 72 | 75.854 | 5.000 | 133.585 | 19.208 |
| 改变 3D 视角及抓图 | 36 | 137.258 | 6.275 | 142.308 | 7.259 |
| 顶视图按下并松开鼠标 | 60 | 10.623 | 0.928 | 12.451 | 1.170 |

缩放 72 对、转向 36 对和点选前后 6 对图像的 SHA-256 全部一致。每次缩放一格，放大 12 步再缩小 12 步。相机位置固定在 (-3600,-3100,490)，偏航 31–42°，俯仰 -18°，水平视角 85°。抓图计时包括同步绘制和读回，哈希在计时外。点选计时不含后续绘制。以上均非物理显示帧间隔。

**框选单独对照。** 已共享几何、尚未加入空间索引的[中间版](../../build_qa/vertex-lag-1220/region-before.log)从顶视图 (4,4) 框到中心，松开鼠标至抓图完成两次分别为 1193.567 和 1182.310 ms，最终版三次为 20.481、21.379、20.227 ms，五张图的哈希一致。两组并非完整原版与最终版对照。

**125% 缩放单独对照。** 通过 `QT_SCALE_FACTOR=1.25` 测一轮，顶视图为 469 × 275。以[已优化几何和索引、逐点画方块的版本](../../build_qa/vertex-lag-1220/scaled.log)对比[最终版](../../build_qa/vertex-lag-1220/scaled-final.log)。首轮界面事件从 864.732 降到 277.710 ms。24 次缩放中位数从 44.227 降到 14.049 ms，P95 从 213.032 降到 58.717 ms。12 次转向中位数从 206.501 降到 50.558 ms，P95 从 214.894 降到 63.968 ms。20 次点选中位数从 0.919 变为 0.936 ms，P95 从 0.974 变为 1.238 ms。框选松开至抓图从 227.365 降到 99.825 ms。39 对图像哈希一致。这一比例下仍能感到停顿。

## 复现

在 VS 2022 x64 开发者 PowerShell 的项目根目录运行，使用新的独立 QA 目录。旧版对照保留同一测量代码，首次采样时尚未加入末尾的框选步骤。基线旧代码的场景共享断言会失败。

```powershell
$b = 'build_qa/vertex-lag-1220-repro'
New-Item -ItemType Directory "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:Path = "$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_VERTEX_GRID = "$pwd/$b/grid.map"
@'
import os
from tools.performance.brush_stress import box
with open(os.environ['GAMS_VERTEX_GRID'], 'x') as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4363):
        f.write("\n".join(box(i//66*208+i%66))+"\n")
    f.write("}\n")
'@ | python -B -
$case = '--gtest_filter=BrushSelection.VertexViewsKeepSharedGeometryWhileZoomingAndPicking'
& "$b/gams_ui_tests.exe" $case --gtest_repeat=3
$env:QT_SCALE_FACTOR = '1.25'
& "$b/gams_ui_tests.exe" $case
$env:QT_SCALE_FACTOR = $null
$env:GAMS_VERTEX_GRID = $null
& "$b/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:BrushReshape.*:VertexDock.*:WireRasterTest.*:CommandBarGeometry.*:EditorLayoutTest.*Grid*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:BspWorkspace.Vulkan*:BspTransfer.Vulkan*" "--gtest_output=xml:$b/ui.xml"
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 验收和未验证项

[回归日志](../../build_qa/vertex-lag-1220/ui.log)和 [GoogleTest XML](../../build_qa/vertex-lag-1220/ui.xml)记录 101 项中 99 项通过、2 项按条件跳过，另有 5 项默认禁用。设置 `$env:GAMS_BRUSH_GRID="$pwd/$b/grid.map"` 后补跑 `--gtest_filter=BrushSelection.StressGridDragNudgeAndDuplicate`，[移动、微调和复制测试](../../build_qa/vertex-lag-1220/stress.log)通过。去重合计 100 项通过，未运行需要额外固体 HINT 样例和 VHLT 的对接编译测试。回归覆盖拖动取消、共边变形、撤销字节一致、近邻边界、点选、旧 OpenGL 设置下的 MAP 和 F5 Vulkan、BSP Vulkan。测试目录未见文件名含 OpenGL 的模块。[主程序启动自检](../../build_qa/vertex-lag-1220/smoke.log)退出码为 0。

未访问或修改真实地图，未启动游戏或 HLDS，未更换编译器，未打包发布。未测原视频地图、真实屏幕输入延迟、批量变形提交时间、x86、长期内存占用和其他 DPI。不得据此推断具体地图帧率。

## 高 DPI 追加检查

初次用 `QT_SCALE_FACTOR` 设为 [1.5](../../build_qa/vertex-lag-1220/scale-1.5.log) 和 [2](../../build_qa/vertex-lag-1220/scale-2.log) 时，极小顶视图下整图点选找不到红色像素。200% 时还出现重设视图后两帧不一致。[延长等待并按 Shift](../../build_qa/vertex-lag-1220/verify-2.log)没有解决。保留这两项观察作为限制，不能保证密集重叠时单个选中点一定可见。

只调整测试步骤。工具面板布局稳定后再取景，顶视图高度不足 250 时围绕点选目标放大 9 格，抓取选中图后恢复全图再框选。设置 `GAMS_VERTEX_IMAGES` 为输出路径前缀可另存三张图。新路线[100%](../../build_qa/vertex-lag-1220/fit-1.log)、[125%](../../build_qa/vertex-lag-1220/fit-1.25.log)、[150%](../../build_qa/vertex-lag-1220/fit-1.5.log)、[200%](../../build_qa/vertex-lag-1220/fit-2.log)和[默认小场景](../../build_qa/vertex-lag-1220/fit-small.log)通过。200% 下顶视图为 181 × 172，[全图](../../build_qa/vertex-lag-1220/fit-2-first.png)和[复位图](../../build_qa/vertex-lag-1220/fit-2-restored.png)逐像素相同。[放大后](../../build_qa/vertex-lag-1220/fit-2-picked.png)可辨认红点。此处未作 150% 和 200% 原版性能对照，不替换前文计时数据。

## 清理

先保存报告和测试数据，再按[清单](../../build_qa/vertex-lag-1220/rebuildable.csv)逐项核对、清理本轮生成的合成地图、临时探针、测试运行器和可重建编译文件。保留主程序、运行依赖、测试源码、日志、摘要和截图。

实删 472 个文件，文件长度合计 574,920,734 字节（548.29 MiB），清单内剩余 0 项。未测磁盘分配单元变化。[清理后启动自检](../../build_qa/vertex-lag-1220/smoke-clean.log)退出码为 0，主程序 SHA-256 不变。[最终状态](../../build_qa/vertex-lag-1220/final-status.txt)保留原有改动，暂存区为空，`git diff --check` 通过。
