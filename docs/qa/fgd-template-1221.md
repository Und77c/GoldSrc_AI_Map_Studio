# 用模板创建点实体的类下拉框 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-fgd-template-1221) · [程序摘要](../../build_qa/fgd-template-1221/hash.log) · [CMake 配置](../../build_qa/fgd-template-1221/config.log) · [首次构建](../../build_qa/fgd-template-1221/build.log) · [更新嵌入手册后构建](../../build_qa/fgd-template-1221/rebuild.log)

## 条件和复现

基线为 56a1d5b 和工作区原有改动。Windows x64、MSVC 19.44、Qt 6 Widgets、CMake、Ninja Release、GoogleTest。只使用临时合成 MAP、固定样例和项目 FGD。项目根目录下运行，使用新的测试目录保留本轮记录。

```powershell
$b='build_qa/fgd-template-repeat'
New-Item -ItemType Directory "$b/tmp","$b/images" -ErrorAction Stop | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_SCALE_FACTOR='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_TEMPLATE_SHOTS="$pwd/$b/images"
& "$b/gams_ui_tests.exe" '--gtest_filter=StudioDesktop.TemplateClassMenuShowsTenNamesAndSelectedFgd:StudioDesktop.FgdVirtualDefaultsTemplateCaptureAndReplacementCancellation:EntityGuide.PointAndBrushClassMenusShowTenNamesAndSourceAfterSelection:EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap:Desktop.ConfigurationPagesAndApplyCancel:AssetBrowser.OpenIndexedEntriesPlaceAndUndo' *> "$b/ui.log"
Write-Output "ui exit $LASTEXITCODE"; Get-Content "$b/ui.log" -Tail 9
$env:QT_SCALE_FACTOR='2'
New-Item -ItemType Directory "$b/images/zoom" -Force | Out-Null
$env:GAMS_TEMPLATE_SHOTS="$pwd/$b/images/zoom"
& "$b/gams_ui_tests.exe" '--gtest_filter=StudioDesktop.TemplateClassMenuShowsTenNamesAndSelectedFgd:StudioDesktop.FgdVirtualDefaultsTemplateCaptureAndReplacementCancellation' *> "$b/zoom.log"
Write-Output "zoom exit $LASTEXITCODE"; Get-Content "$b/zoom.log" -Tail 7
```

## 界面和数据核对

| 操作 | 正常缩放 | 两倍缩放 |
| --- | --- | --- |
| 选中 ambient_generic | [查看](../../build_qa/fgd-template-1221/images/ambient.png) | [查看](../../build_qa/fgd-template-1221/images/zoom/ambient.png) |
| 展开列表并滚动 | [查看](../../build_qa/fgd-template-1221/images/menu.png) | [查看](../../build_qa/fgd-template-1221/images/zoom/menu.png) |
| 选中 game_counter_set | [查看](../../build_qa/fgd-template-1221/images/selected.png) | [查看](../../build_qa/fgd-template-1221/images/zoom/selected.png) |


## 实测结果

- [正常缩放 6 项通过](../../build_qa/fgd-template-1221/ui.log)，[两倍缩放 2 项复测通过](../../build_qa/fgd-template-1221/zoom.log)。两种缩放的列表截图均可见 10 个类名和滚动条，行内无 FGD 文件名。选中后在框下显示来源。宽度不足时省去 FGD 前缀，保留文件名。
- 在模板窗口切换 ambient_generic、info_overview_point 和 game_counter_set，核对 Counter-Strike 与 ZHLT 的中文 FGD 来源。点击 game_counter_set 后预览和草稿一致，创建的实体只有 classname 字段，原合成 MAP 的哈希未变。
- 已保存的 relay 模板按实际类 node 显示 source.fgd，缺少定义时清空来源，保留原模板名称及重复键。另检查点实体、固体实体、对象属性、配置页和资源放置涉及的共用控件。

## 未验证项

未测试 x86、全部第三方 FGD 或其他语言布局。未使用真实地图，未启动游戏或 HLDS，未做性能估算或全量回归，未打包发布。

## 清理

已按[本轮清单](../../build_qa/fgd-template-1221/cleanup.csv)清理并核实 461 个中间文件、测试程序及缓存，删除文件长度合计 606135116 字节（578.06 MiB）。保留测试版、运行依赖、截图和日志。未测磁盘分配块的变化。
