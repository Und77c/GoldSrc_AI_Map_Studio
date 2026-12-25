# 关闭最后一张地图后返回欢迎页 · 2026-12-22

返回时读取本次会话最新的记录。新近打开的地图排在前面，关闭顺序不改变排名。未保存过的新建地图不进入历史。关闭整个主窗口仍按退出流程处理。

![关闭最后一张地图后显示最近打开的两张合成地图](map-return.png)

## 实测

基于 `3c8c9b9` 的已有工作区，保留用户更改。Windows x64、MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、Ninja Release 和 GoogleTest 1.15.2。临时 INI 设置，使用仓库的房间样例、临时 MAP 副本、合成 BSP 和导入格式样例。测试版 [gams.exe（已清理）](refine-1224.md#archive-map-return) 的 SHA256 为 `032FE6B9A9C82A34FD9C8CBD3FB6AD7338EE3C8B57E77A8D16057A3FF1082220`。

100% 缩放下 16 项全部通过，用时 11.106 秒，见[日志](../../build_qa/map-return/final100/tests.log)和 [XML](../../build_qa/map-return/final100/tests.xml)。150% 缩放下相同 16 项全部通过，用时 11.899 秒，见[日志](../../build_qa/map-return/final150/tests.log)、[XML](../../build_qa/map-return/final150/tests.xml)和[返回欢迎页截图](../../build_qa/map-return/final150/returned.png)。两张截图均检查了按钮、最近记录和标签栏。

- 先关闭较晚打开的地图，剩余标签继续显示。关闭最后一个标签后验证欢迎页、历史顺序、单击重开、再次返回后的置顶与去重，并检查窗口最大化后标签栏仍隐藏。
- 从菜单栏的小叉反复关闭地图，返回后用 Ctrl+N 新建、Ctrl+O 取消或打开。检查取消放弃草稿能保留修改，确认放弃后空列表仍可用。
- 关闭最后一个 MAP 时若仍有 BSP 就保留 BSP，关闭最后一个 BSP 后返回欢迎页，再次打开可恢复标签。另测关闭主窗口时逐个确认未保存的地图。

## 复现

保留[配置](../../build_qa/map-return/config.log)、[构建](../../build_qa/map-return/build.log)和[最终增量构建](../../build_qa/map-return/verify.log)日志。在项目根目录使用新建的 QA 目录执行。

```powershell
$b='build_qa/map-return-repro'
if (Test-Path -LiteralPath $b){ throw $b }
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
& 'F:\VSBuildTools2022\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG='1033'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON *> "$b/config.log"; if ($LASTEXITCODE) { Get-Content "$b/config.log" -Tail 8; exit 1 }
cmake --build $b -j 10 --target gams gams_ui_tests -- -k 0 *> "$b/build.log"; Get-Content "$b/build.log" -Tail 10
foreach ($scale in @(1,1.5)) {
  $env:QT_SCALE_FACTOR = [string]$scale
  $out = "$b/scale-$scale"
  $env:GAMS_LAYOUT_SCREENSHOTS = "$pwd/$out"
  New-Item -ItemType Directory -Path $out -Force | Out-Null
  & "$b/gams_ui_tests.exe" '--gtest_filter=MapLaunch.*:RecentMaps.*:EditorLayoutTest.ClosingLastMapFromMenuBar*:EditorLayoutTest.ClosingTheWorkspaceChecksEveryDirtyMapBeforeExiting:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:BspWorkspace.MultipleBspTabsSurviveLastMapClosingAndReturnToEmptyWorkspace:CopyDesktop.FirstSaveBindsPathThenCtrlSBacksUpWithoutPicker' "--gtest_output=xml:$out/tests.xml" *> "$out/tests.log"
}
```

## 未验证项

只运行与关闭、启动页和最近地图有关的专项测试。未用真实地图或用户设置，未测试后台编译取消期间的关闭操作。没有估算或测量性能收益，未运行全量回归、游戏或打包流程。

## 清理

保存测试版、运行依赖、上方日志与截图。按[清单](../../build_qa/map-return/cleanup.csv)仅处理本轮可重建的中间文件和重复抓图。

清理前目录内文件共 720,393,943 字节，清理后共 100,610,057 字节。按文件长度实测移除 473 个文件，共 619,783,886 字节（591.07 MiB）。复查报告链接、测试版哈希、Git 状态和空白差异。
