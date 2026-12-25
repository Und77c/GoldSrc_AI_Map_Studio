# 门属性实时预览专项 · 2026-12-24

[本地测试版](../../build_qa/door-live-1224/gams.exe) · [使用说明](../../apps/desktop/README.md#在-map-里看门怎么开) · [合成场景与断言](../../tests/integration/door_preview.cpp)

## 实测

在 Windows x64、MSVC 2022 Release、Qt 6 Widgets 下分别设置 `QT_SCALE_FACTOR=1` 和 `1.5`。每档 21 项专项用例全部通过。旧设置指定 OpenGL 时，实际使用 Vulkan 和 NVIDIA GeForce RTX 5070。见 [100% 日志](../../build_qa/door-live-1224/check100/result.log)、[100% 设备记录](../../build_qa/door-live-1224/check100/result.xml)、[150% 日志](../../build_qa/door-live-1224/check150/result.log)和 [150% 设备记录](../../build_qa/door-live-1224/check150/result.xml)。[启动检查](../../build_qa/door-live-1224/smoke.log)退出码为 0。

- 打开合成 MAP，载入中文 CS FGD。门宽 80、高 96，初始角度为 `0 0 0`，边距为 `8`。双击输入 `-100` 后，[右移终点](../../build_qa/door-live-1224/check100/lip.png)向外伸展。再输入 `90 0 0` 后，[向下的路径](../../build_qa/door-live-1224/check100/down.png)在 3D、XZ、YZ 中同时可见，XY 用 ⊗ 表示。按几何规则，行程分别为 180 和 196 个单位。图中紫黑方格是无外部纹理的合成墙面。
- 仍在编辑且单元格尚保留旧值时，先监测透视图和 XZ 视图收到绘制事件，再检查橙色像素位置。只输入 `-` 或 `90 0` 时路径保持。按 Esc 恢复当前格，调 Yaw 也会改变方向。取消后草稿版本、内容、撤销栈和两视图的终点不变。确认后重新选中门比对高亮终点，两项修改一次撤销即可还原。确认和撤销沿用场景重建后清空选区的行为。
- 首轮连续编辑在第二格失败。[复现日志](../../build_qa/door-live-1224/run4/result.log)记录该行可编辑却没有文本框。提交上一格时，选项刷新误删了表格正在使用的文本框。改为只移除下拉框后可以连续编辑。[中间验证](../../build_qa/door-live-1224/run5/result.log)发现确认后选区清空，随后将确认和撤销后的像素检查改为先恢复同一选区。输入中与取消后的检查不重新选择。
- 另测了零行程恢复、初始打开、重复参数不触发重绘、旋转门转轴和场景切换、远景隐藏、密集门限额、FGD 下拉选项与默认值，以及 F5 共用的两项门运动逻辑。

## 复现

在仓库根目录用 [构建脚本](../../build_qa/door-live-1224/build.cmd)和[专项范围](../../build_qa/door-live-1224/focus.cmake)构建 `gams`、`gams_ui_tests`。本轮工作区从 `7db42e6` 的已有本地修改开始，未更改默认启动版本。构建时 Qt 部署工具报告缺少 `.deps/translations/catalogs.json`，详见[部署日志](../../build_qa/door-live-1224/build6.log)。应用自带中文界面和中文 FGD 在测试中正常显示。

```powershell
$b = 'build_qa/door-live-1224'
[void][IO.Directory]::CreateDirectory("$pwd/$b/tmp")
& "$b/build.cmd"
$env:TEMP = "$pwd/$b/tmp"
$env:TMP = $env:TEMP
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$filter = 'DoorPreview.*:WalkEntities.RotatingPanelsUseOriginBrushForMeshTexturesAndCollision:WalkEntities.ManagerSchedulesSlidingAndRotatingDoorsFromOneActivation:EditorLayoutTest.SlidingDoorChoicesShowZeroDefaultsAndPreserveLegacyValues:EditorLayoutTest.ObjectPropertyChoicesDisplayLabelsAndStoreMapValues:EditorLayoutTest.ObjectPropertiesStagesYawFlagsAndVisibility:EditorLayoutTest.OpeningPlayerPropertiesKeepsMissingAnglesImplicit:EditorLayoutTest.SelectedFgdDoorShowsDirectionUntilItsFgdIsRemoved'
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR = $scale
    $out = "$pwd/$b/tmp/replay-$scale"
    [void][IO.Directory]::CreateDirectory($out)
    $env:GAMS_LAYOUT_SCREENSHOTS = $out
    & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$out/result.xml"
}
```

另在独立 PowerShell 进程执行 `build_qa/door-live-1224/gams.exe --smoke-test`。

## 范围

约 16 毫秒是合并输入事件的定时器设置。未测端到端延迟或大图连续打字时的帧率，不从定时器间隔推算性能。未使用真实地图、游戏、HLDS 或全量回归，未打包或发布。

## 清理核验

按[清单](../../build_qa/door-live-1224/cleanup.csv)移除本次构建中间文件、临时缓存和重复截图共 454 个。逐项核实文件不再存在，按清理前文件长度合计释放 496,189,958 字节（473.20 MiB）。保留测试版和运行依赖、测试程序、脚本、日志及截图。[清理后启动复查](../../build_qa/door-live-1224/post-clean.log)退出码为 0。
