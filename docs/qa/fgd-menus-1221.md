# 点实体和固体实体类下拉框 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-fgd-menus-1221) · [程序摘要](../../build_qa/fgd-menus-1221/hash.log) · [配置](../../build_qa/fgd-menus-1221/config.log) · [构建](../../build_qa/fgd-menus-1221/build.log) · [手册更新后构建](../../build_qa/fgd-menus-1221/rebuild.log)

## 条件和复现

沿用 56a1d5b 及工作区已有改动。Windows x64、MSVC 2022、Qt 6 Widgets、CMake、Ninja Release、GoogleTest。使用项目自带的房间固定样例、Counter-Strike 中文 FGD 及临时合成 FGD。以下命令在项目根目录执行，使用新目录保留本轮证据。

```powershell
$b='build_qa/fgd-menus-repeat'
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
$env:GAMS_FGD_MENU_SHOTS="$pwd/$b/images"
& "$b/gams_ui_tests.exe" '--gtest_filter=EntityGuide.PointAndBrushClassMenusShowTenNamesAndSourceAfterSelection:EntityGuide.FgdSourceTracksIncludesCompanionsAndReloadWithoutChangingClassNames:Desktop.ConfigurationPagesAndApplyCancel:AssetBrowser.OpenIndexedEntriesPlaceAndUndo:StudioDesktop.FgdVirtualDefaultsTemplateCaptureAndReplacementCancellation:EditorLayoutTest.ToolRailSwitchesObjectAndTextureControls:EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap' *> "$b/layout-ui.log"
Write-Output "ui exit $LASTEXITCODE"; Get-Content "$b/layout-ui.log" -Tail 9
$env:QT_SCALE_FACTOR='2'
New-Item -ItemType Directory "$b/images/zoom" -Force | Out-Null
$env:GAMS_FGD_MENU_SHOTS="$pwd/$b/images/zoom"
& "$b/gams_ui_tests.exe" '--gtest_filter=EntityGuide.PointAndBrushClassMenusShowTenNamesAndSourceAfterSelection' *> "$b/layout-zoom.log"
Write-Output "zoom exit $LASTEXITCODE"; Get-Content "$b/layout-zoom.log" -Tail 7
```

## 界面留存

| 位置 | 菜单 | 选定后 | 两倍缩放 |
| --- | --- | --- | --- |
| 点实体 | [展开](../../build_qa/fgd-menus-1221/images/editorPointClass-menu.png) | [light](../../build_qa/fgd-menus-1221/images/editorPointClass-selected.png) | [展开](../../build_qa/fgd-menus-1221/images/zoom/editorPointClass-menu.png) · [已选](../../build_qa/fgd-menus-1221/images/zoom/editorPointClass-selected.png) |
| 固体实体 | [展开](../../build_qa/fgd-menus-1221/images/editorBrushClass-menu.png) | [func_door](../../build_qa/fgd-menus-1221/images/editorBrushClass-selected.png) | [展开](../../build_qa/fgd-menus-1221/images/zoom/editorBrushClass-menu.png) · [已选](../../build_qa/fgd-menus-1221/images/zoom/editorBrushClass-selected.png) |

## 实测结果

- [最终构建](../../build_qa/fgd-menus-1221/layout-build.log)成功。[正常缩放 7 项通过](../../build_qa/fgd-menus-1221/layout-ui.log)，[两倍缩放 1 项复测通过](../../build_qa/fgd-menus-1221/layout-zoom.log)。测试通过点击箭头展开菜单，滚动并选择条目，检查菜单关闭、来源文件、完整路径、控件尺寸和草稿修订号。两种缩放下都能看到完整类名和文件名，窄面板在空间不够时先省去 FGD 前缀。
- 点实体从完整列表滚动选择 `light`。固体实体的实际可绑定名单正好有 10 个，选中 `func_door` 后在测试控件里临时加第 11 项，检查出现滚动条并能滚到底，随后移除。应用没有新增可绑定类型。
- 重新导入 FGD 时，选中项下方更新实际来源，找不到定义时清空。重名来源仍可用上级目录区分。复核了配置中的两个默认类、放置资源、模板数据、属性窗口和工具切换。
- [初次检查](../../build_qa/fgd-menus-1221/ui.log)把可绑定固体类数量误当成超过 10 个。[调整用例后](../../build_qa/fgd-menus-1221/final-ui.log)和[定位时](../../build_qa/fgd-menus-1221/checked-ui.log)，直接调用弹窗方法后立即模拟点击，固体列表仍处于打开状态。测试改用点击箭头、等待窗口显示再选择，[两种控件均通过](../../build_qa/fgd-menus-1221/verified-ui.log)。随后增加选中后等待布局完成的控件高度及位置检查，截图在此之后采集。

## 范围

未使用真实地图，未启动游戏或 HLDS，未跑全量回归，未打包或发布。未验证 x86、所有第三方 FGD、全部语言和其他缩放比例。未估算性能。

已按[本轮清单](../../build_qa/fgd-menus-1221/cleanup.csv)清理并核实 461 个中间文件、测试程序及缓存，删除文件长度合计 605,905,397 字节（577.8 MiB）。保留测试版、运行依赖、截图和日志。未测磁盘分配块的变化。
