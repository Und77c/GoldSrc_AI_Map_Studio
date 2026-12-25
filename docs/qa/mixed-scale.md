# 混合框选平移和拉伸测试

2026-12-20，Windows x64，MSVC 2022，Qt 6 Widgets，CMake Ninja Release，GoogleTest。基线为 `8d95164a8c7c8f0520dab058332994400e5768eb` 加[已有改动](../../build_qa/mixed-scale/status.txt)。没有暂存差异，已修改 79 个文件，未跟踪 49 项，[改动统计](../../build_qa/mixed-scale/diff.txt)为增加 7,903 行、删除 806 行。仅在 [build_qa/mixed-scale](../../build_qa/mixed-scale/) 构建[测试版（已清理）](refine-1224.md#archive-mixed-scale)，没有打包和发布。只使用合成数据和测试夹具。

## 行为和回归

- [修改前复现](../../build_qa/mixed-scale/red.log)时，拉伸没有显示点实体目标，灯的 X 仍为 −24，预期为 −12。现以固体选框对边为固定边，选中点实体的坐标跟着拉伸，只写 `origin`。选区外对象保持不变。
- [专项测试](../../build_qa/mixed-scale/final-focus.log) 6 项通过。覆盖 1 和 512 个固体时的预览像素、拉伸、继续平移、反向缩小、取消、撤销及重做，包含原本就在固体边界外的选中点。使用测试风扇模型检查文件名和大小字段。开启、关闭纹理锁分别对比批量和通用写入的完整 MAP 字节，检查门的显式原点、模型比例文本 `1.250` 和越界整组拒绝。中途曾让纯世界地图小选区错过加速，[原测试发现](../../build_qa/mixed-scale/stage-focus.log)后已恢复并复测。
- [Windows 回归](../../build_qa/mixed-scale/regression.log)实际运行 154 项，152 通过、1 跳过、1 失败，另有 9 项禁用。[隔离剪贴板补测](../../build_qa/mixed-scale/offscreen.log)通过。合计 153 项通过。覆盖框选、固体变换、视口预览、Vulkan、旧渲染设置和点选等。详见 [XML](../../build_qa/mixed-scale/regression.xml)。
- 唯一失败项 `MapEditor.PerspectiveWireFollowsDragGripsAndAllShapeSettingsUntilEnter` 在 [map_editor.cpp 第 4143 行](../../tests/integration/map_editor.cpp#L4143) 要求 12 个形状，实际 11 个。[上一测试版对照](../../build_qa/mixed-scale/priorWire.log)同样失败。保留已有菜单和断言，该断言之后的步骤未执行。

## 同场景实测

[用例](../../tests/integration/brush_selection.cpp)在 Windows 验证渲染器为 Vulkan，显卡 NVIDIA GeForce RTX 5070。窗口 1440×900，俯视图 420×302，网格 16。两组 Valve 220 数据分别选中 4,096 或 32,768 个世界固体、64 个 func_wall 和 2,048 或 8,192 个 light、info_target。另留两个固体和一个点在框外。每版每组启动 3 个独立进程，日志名为 `{before,final}-{0,1}-{1,2,3}.log`，见[汇总](../../build_qa/mixed-scale/compare.log)、[大场景基线样本](../../build_qa/mixed-scale/before-1-1.log)和[最终样本](../../build_qa/mixed-scale/final-1-1.log)。

先从固体平移 (96, 48, 0)，随即从点实体平移 (−96, 48, 0)，第三次平移松手后按 Esc。另开场景固定左边 −688，将右边从 504 拉至 624。移动耗时含 Qt 事件处理，每次 8 步，共 24 个样本，可能有多步吸附到同一格。松手等待取 3 次中位数，从释放前到观察到后台任务结束，取消一行包含 Esc。单位均为毫秒。

| 框选数 | 操作 | 移动中位数 / P95 原版 | 移动中位数 / P95 本版 | 松手等待原版 → 本版 |
| ---: | --- | ---: | ---: | ---: |
| 6,208 | 从固体拖动 | 2.36 / 4.94 | 2.25 / 4.55 | 59.39 → 49.16 |
| 6,208 | 接着从点实体拖动 | 4.11 / 44.41 | 3.78 / 37.23 | 59.65 → 47.60 |
| 6,208 | 拉伸 | 1.66 / 2.21 | 3.67 / 4.42 | 125.66 → 60.73 |
| 6,208 | 第三次拖动并取消 | 2.40 / 42.66 | 2.14 / 39.28 | 27.60 → 27.38 |
| 41,024 | 从固体拖动 | 4.97 / 10.34 | 3.09 / 6.74 | 246.64 → 228.70 |
| 41,024 | 接着从点实体拖动 | 9.38 / 117.71 | 5.71 / 53.12 | 242.87 → 217.07 |
| 41,024 | 拉伸 | 3.01 / 3.59 | 5.59 / 6.50 | 872.39 → 256.40 |
| 41,024 | 第三次拖动并取消 | 5.15 / 136.04 | 3.07 / 68.05 | 93.29 → 132.75 |

原版拉伸漏掉了点实体预览和位置写入，两版拉伸实际工作量不同。本版拉伸时每步多花约 2 至 3 毫秒，松手等待明显缩短。大场景连续平移仍有单步超过 50 毫秒，最后取消等待增加约 39 毫秒。没有测量整帧呈现时间、真实地图、所有硬件或全仓测试，不能据此推算 FPS。

## 复测命令

从仓库根目录运行。保留[构建脚本](../../build_qa/mixed-scale/build.cmd)、[构建日志](../../build_qa/mixed-scale/final-build.log)、[测量脚本](../../build_qa/mixed-scale/bench.ps1)、[统计脚本](../../build_qa/mixed-scale/compare.py)和[回归脚本](../../build_qa/mixed-scale/regress.ps1)。基线和最终版分别用 before、final 标签，复测可改用 repeat 保留原始记录。

```powershell
$qa = 'build_qa/mixed-scale'
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:TEMP = "$pwd/$qa/tmp"
$env:TMP = $env:TEMP
& "$qa/build.cmd"
& "$qa/gams_ui_tests.exe" '--gtest_filter=BrushSelection.MixedScale*:BrushSelection.MixedMarqueeInvalidPoint*:BrushSelection.PreparedScale*:BrushSelection.PartialWorldMove*'
& "$qa/bench.ps1" final 3
python -B "$qa/compare.py" final
& "$qa/regress.ps1"
& 'build_qa/selected-turn/gams_ui_tests.exe' '--gtest_filter=MapEditor.PerspectiveWireFollowsDragGripsAndAllShapeSettingsUntilEnter'
$env:QT_QPA_PLATFORM = 'offscreen'
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "$pwd/.deps/plugins/platforms"
& "$qa/gams_ui_tests.exe" '--gtest_filter=BrushClipboard.MenuAndShortcutsPasteCancelCutDeleteUndoWholeGroup'
```

## 清理

保存[生成文件清单](../../build_qa/mixed-scale/manifest.csv)和[删除清单](../../build_qa/mixed-scale/cleanup.csv)，核对路径、链接、文件大小和占用后删除 391 个本轮编译中间文件和缓存。逐项确认已删除，按文件长度合计释放 534,630,623 字节（509.86 MiB）。合成 MAP 已随临时目录移除。保留测试版、运行依赖、测试源码、原始日志和复测脚本。
