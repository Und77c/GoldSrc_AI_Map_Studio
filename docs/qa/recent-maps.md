# 欢迎页最近打开的地图 · 2026-12-22

单击列表中的地图即可打开。最多保留 10 条，最近打开的在最上方。同名文件可通过第二行的目录区分，悬停可看完整路径。单击右侧的 × 只移除这一条记录。旧版本仅记录目录，首次使用时没有旧文件列表。通过工程打开的地图记为源 MAP，点击时只加载地图，不恢复工程配置。

![同名地图、目录和格式](recent-maps.png)

[空列表](recent-maps-empty.png) · [150% 缩放](../../build_qa/recent-maps/final150/recent.png)

## 实测

沿用 `3c8c9b9` 工作区和已有改动。Windows x64、MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、CMake Ninja Release、GoogleTest 1.15.2。使用隔离的 INI 设置、合成路径、临时副本及仓库的房间 MAP、BSP 和 JMF 测试样例。[测试版 gams.exe（已清理）](refine-1224.md#archive-recent-maps) 的 SHA256 为 `4FFD177AEBD13F8FBA932C738A218B7EFE9C84E2922B5AA01EB0842F1CFA93B7`。

- 初测 15 项通过，8.257 秒。见[日志](../../build_qa/recent-maps/initial/tests.log)和 [XML](../../build_qa/recent-maps/initial/tests.xml)。随后补充对单条及空记录从磁盘重读的断言。
- 最终 100% 缩放下 15 项通过，8.165 秒。见[日志](../../build_qa/recent-maps/final100/tests.log)和 [XML](../../build_qa/recent-maps/final100/tests.xml)。
- 最终 150% 缩放下相同 15 项通过，9.014 秒。见[日志](../../build_qa/recent-maps/final150/tests.log)和 [XML](../../build_qa/recent-maps/final150/tests.xml)。

用新设置目录重读已保存的配置并重建欢迎页，检查中文同名路径、单击指定文件及置顶。验证移动文件后的页内提示、移除记录前后文件哈希一致、列表去重及滚动到底、保留 Quake II 导入选择、从原始 BSP 和 JMF 打开、首次保存及拖入路径。检查了语言资源和帮助链接，人工查看两档缩放的中文列表截图。

## 复现

在项目根目录的新 QA 构建目录运行。保留[配置日志](../../build_qa/recent-maps/config.log)、[构建日志](../../build_qa/recent-maps/build.log)、[重新编译](../../build_qa/recent-maps/updated.log)和[最终构建](../../build_qa/recent-maps/verify.log)。

```powershell
$b='build_qa/recent-maps-repro'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
& 'F:\VSBuildTools2022\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG='1033'

cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON *> "$b/config.log"; if ($LASTEXITCODE) { Get-Content "$b/config.log" -Tail 8; exit 1 }
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0 *> "$b/build.log"; Get-Content "$b/build.log" -Tail 10
foreach ($scale in @(1,1.5)) {
  $env:QT_SCALE_FACTOR = [string]$scale
  $out = "$b/scale-$scale"
  $env:GAMS_LAYOUT_SCREENSHOTS = "$pwd/$out"
  New-Item -ItemType Directory -Path $out -Force | Out-Null
  & "$b/gams_ui_tests.exe" '--gtest_filter=RecentMaps.*:MapLaunch.*:MapImport.FileOpenAction*:MapImport.OpenDialogRemembers*:MapImport.NativeAndQuakeDialects*:CopyDesktop.FirstSave*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.MapTabsTrackSameNamesDirtyStateAndProjectReopen' "--gtest_output=xml:$out/tests.xml" *> "$out/tests.log"
}
```

## 范围

测试进程重新读取独立的设置文件，未操作用户的 Windows 注册表，也未用真实地图、断开的网络盘、跨进程重启或其他语言界面做手动验证。未测量或估算启动性能。未运行全量回归、游戏或打包流程。

## 清理

保留上述报告、截图、可执行文件、运行依赖和[清理清单](../../build_qa/recent-maps/cleanup.csv)。清理前该测试目录共 722,692,708 字节。

逐项验证路径、文件大小和占用情况后移除 475 个编译中间文件、缓存及重复抓图，清理后共 103,351,258 字节，按文件长度差实测减少 619,341,450 字节（590.65 MiB）。`build_qa/recent-maps/tmp/VBCSCompiler` 中 11 个 DLL（2,242,352 字节）仍由编译服务加载，暂留。清理后复核 15 个报告链接、测试版哈希、Git 状态及 diff 空白检查。
