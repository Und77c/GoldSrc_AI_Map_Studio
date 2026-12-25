# MAP 框选删除和复制专项验证

2026-12-23，基线 `7db42e6` 及已有工作区修改。Windows x64、MSVC 2022、Qt 6、CMake Ninja Release、GoogleTest。只用内存合成草稿、临时设置和 Qt 离屏剪贴板。测试版位于 `build_qa/region-actions-1223/gams.exe`。

## 实测

在顶视图框选两个点实体，另留两个点实体在框外。按用例增加世界固体和 func_wall。修改前 [6 个用例](../../tests/integration/brush_clipboard.cpp) 全部失败。混合删除留下了选中的两个点实体，纯点多选时删除没有提交且复制不可用。混合复制粘贴和 Ctrl+D 后仍只有 4 个点实体，预期为 6 个。延迟剪切只移动了固体。首轮修复后 6 项通过，追加测试发现纯点多选从点起拖时 Shift 没有创建副本。随后把混合测试中的一个点放在固体轮廓外，单独验证从点起拖。

| 最终专项检查 | 100% | 150% |
| --- | ---: | ---: |
| 框选删除、全图删除保留 worldspawn、一次撤销、复制粘贴、延迟剪切、Ctrl+D、Shift 拖动、特殊粘贴与大选区 | 12/12 | 12/12 |
| 无效成员整批拒绝、剪贴板编码、分组和菜单操作 | 5/5 | 5/5 |
| 混合选区平移后一次撤销 | 1/1 | 1/1 |

大选区框入全部 2,048 个世界固体与 2 个点实体。剪贴板包含 2,048 个固体和两个点。Ctrl+D 后场景有 4,096 个固体和 6 个点，删除选中的副本后恢复到 2,048 个固体和 4 个点。单独运行测试版启动检查，退出码为 0。

## 复现

从项目根目录执行。本轮独立目录的 `focus.cmake` 仅将测试目标源文件限制为 `desktop.cpp`、`brush_selection.cpp`、`brush_clipboard.cpp`。保留本机构建命令、测试程序、运行依赖和日志。修改前及补测日志为 `before.log`、`after1.log` 和 `shift-before.log`，最终结果为 `after2.log`、`after150.log` 和 `smoke.log`。

```powershell
$b = 'build_qa/region-actions-1223'
& "$b/build.cmd"
$env:TEMP = "$pwd/$b/tmp"
$env:TMP = $env:TEMP
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'offscreen'
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR = $scale
    & "$b/gams_ui_tests.exe" '--gtest_filter=MarqueeActions.*:BrushClipboard.*:BrushSelection.MixedMarqueeMovesPointsAndBrushAsOneUndoStep'
}
```

## 清理核验

本轮独立目录中按 `cleanup.csv` 核对并移除 406 个可重建文件，包括目标文件、静态库、构建缓存和重复输出。实测移除文件合计 473,277,170 字节（451.35 MiB）。清理后测试版再次启动检查返回 0，测试日志和复现脚本可读。编译服务仍在运行，暂留 `build_qa/region-actions-1223/tmp/VBCSCompiler` 下的 11 个分析器文件（2,242,352 字节）。Git 差异检查通过。

## 范围

未估算性能收益。未验证真实地图、系统剪贴板跨进程传递、x86、游戏或 HLDS，未运行全量回归，未打包发布。Qt 部署提示缺少系统控件翻译目录，离屏平台提示字体目录缺失，未核对控件翻译和字形。启动检查仅确认测试版窗口及图标加载。
