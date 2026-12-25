# 启动选择和拖入 MAP · 2026-12-22

普通启动默认显示欢迎页。点「加载地图」打开现有文件选择器，支持多选，取消后仍可选择。「新建地图」只创建一张空白地图。也可使用 Ctrl+O 和 Ctrl+N。

![欢迎页](map-launch-welcome.png)

将一个或多个本机 MAP 文件拖到欢迎页、地图视图、标签栏或空工作区均可打开。再次拖入同一文件会切回已有标签。图中第一张地图仍带修改星号，第二个标签是另一个文件。

![拖入两张地图，回到有修改的第一张](map-launch-dropped.png)

## 实测

基于 3c8c9b9 的现有工作区保留已有修改及未跟踪文件。Windows x64、MSVC 2022 19.44、Qt 6.8.1 Widgets、C++20、Ninja Release、GoogleTest 1.15.2。独立测试进程使用临时设置，数据来自固定房间样例、配套 grid.wad、临时副本和合成工程。测试版 [gams.exe（已清理）](refine-1224.md#archive-map-launch) 的 SHA256 为 `64F54198B861BBE44CB7BB02D099325450C6FFFC2C0DA214A343E83DD9CE15DB`。

- 100% 缩放下 13 项通过，用时 9.148 秒。见[日志](../../build_qa/map-launch/final100/tests.log)和 [XML](../../build_qa/map-launch/final100/tests.xml)。
- 150% 缩放下相同 13 项通过，用时 9.579 秒。见[日志](../../build_qa/map-launch/final150/tests.log)、[XML](../../build_qa/map-launch/final150/tests.xml)、[欢迎页](../../build_qa/map-launch/final150/welcome.png)、[同名标签](../../build_qa/map-launch/final150/map-tabs.png)和[窗口错开](../../build_qa/map-launch/final150/two-map-windows.png)。再[单独复测两项](../../build_qa/map-launch/recheck150/tests.log)均通过。
- [程序启动检查](../../build_qa/map-launch/final-smoke.log)退出码为 0。该模式使用隔离设置并跳过欢迎页。欢迎页使用 MapWorkspace 的正常启动分支测试。拖入截图的控制台显示 Vulkan 与 NVIDIA GeForce RTX 5070。
- 五项 MapLaunch 测试覆盖欢迎页、新建、引导时机、取消选择、快捷键、直接关闭、拖入文件和启动路径。检查中英文混排、空格、大小写扩展名、多文件、重复路径、无效类型、目录、非本地 URL、拒绝移动操作、打开失败后重试、关闭全部地图后重新拖入。草稿编号、修改状态、修订号和源文件哈希均按预期保留。
- 其余八项检查文件选择与目录记忆、关闭最后一张地图、同名标签、新建时保护未保存修改、BSP 标签、引导和多语言资源。Qt 部署工具提示本机缺少 .deps/translations/catalogs.json，自带的界面 JSON 和手册资源检查通过。

## 排查记录

1. [配置](../../build_qa/map-launch/config.log)后，[第一次并行构建](../../build_qa/map-launch/build.log)使用了功能尚未写完时的对象文件，链接找不到启动页函数。完成[增量编译](../../build_qa/map-launch/welcome.log)后[首轮](../../build_qa/map-launch/initial/tests.log)为 9/12。显式处理 Qt 延迟销毁事件后检查欢迎页释放。语法损坏的 MAP 可能仍可读取，改为拖放后移动临时样例、验证文件确实不可读。[再次构建](../../build_qa/map-launch/docs.log)后[复测](../../build_qa/map-launch/check/tests.log)为 11/12。
2. 多地图恢复子窗口时 Qt 还原了旧标题，实际载入路径和当前标签正确。恢复后同步标题，[编译](../../build_qa/map-launch/verify.log)后 [100% 检查](../../build_qa/map-launch/scale100/tests.log)和[启动检查](../../build_qa/map-launch/smoke.log)通过。
3. [150% 首次检查](../../build_qa/map-launch/scale150/tests.log)的五项启动测试均通过，同名标签切换后立即抓图发生访问异常，随后三项也报错。[再次运行](../../build_qa/map-launch/repeat150/tests.log)、[旧测试版](../../build_qa/map-launch/baseline150/tests.log)及[单项抓图](../../build_qa/map-launch/tabs150/tests.log)复现了同名标签问题，[不抓图](../../build_qa/map-launch/noCapture/tests.log)时单项通过。[另测其余场景](../../build_qa/map-launch/others150/tests.log)发现高缩放下新旧窗口的左上角可能重合。
4. [调整窗口偏移](../../build_qa/map-launch/cascade.log)后，[新建及草稿保护](../../build_qa/map-launch/offset150/tests.log)通过，[同名标签截图](../../build_qa/map-launch/cascade150/tests.log)仍异常。[测试重新编译](../../build_qa/map-launch/sync.log)前增加 Qt 事件处理，确认切换完成后仍是目标文档，再执行原来的整窗抓图。[两项复测](../../build_qa/map-launch/sync150/tests.log)和最终两种缩放均通过。未定位 Qt 即时抓图异常的底层调用栈。

## 复现

从 VS 2022 x64 开发者 PowerShell 进入项目根目录。请使用新的 QA 目录。

```powershell
$b='build_qa/map-launch-repeat'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'

cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
$filter='MapLaunch.*:MapImport.FileOpenAction*:MapImport.OpenDialogRemembers*:EditorLayoutTest.ClosingLastMapFromMenuBar*:EditorLayoutTest.NewMapKeepsDirtyDraft*:EditorLayoutTest.MapTabsTrackSameNames*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:BeginnerGuide.OnlyOffersOnce*:BspWorkspace.MultipleBspTabsSurviveLastMapClosing*'
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$b/scale$scale/tests.xml"
}
$env:QT_SCALE_FACTOR='1'
$env:GAMS_STEAM_ROOT="$pwd\$b\tmp"
Start-Process -FilePath "$pwd\$b\gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 范围和清理

测试向 Qt 窗口发送包含本地路径的拖放事件，并调用启动路径处理函数。未在 Windows 资源管理器中手动拖拽，未验证不同权限进程之间的系统拖放。未使用真实地图、启动游戏或运行全量回归，未打包。没有性能估算。

保留上述截图、原始测试日志、XML、复现测试代码、固定样例、当前测试版和运行依赖。按[清理清单](../../build_qa/map-launch/cleanup.csv)处理本轮独立 QA 目录的构建中间文件、临时合成工程、缓存、空错误输出和重复截图。

清理后复核 561 个文件均已移除。目录文件合计从 723,946,785 字节降至 101,347,778 字节，实测释放 622,599,007 字节（约 594 MiB）。报告中 33 处本地引用均可读取。
