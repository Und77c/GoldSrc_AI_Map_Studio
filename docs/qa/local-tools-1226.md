# 编译器默认列表与本地添加 · 2026-12-26

## 条件和复现

基线 cdc7f4c。开始时 89 个跟踪文件有修改，35 个未跟踪项，暂存区为空。保留先前的工作区内容。仅在 build_qa/local-tools-1226 构建 [Windows x64 测试版](../../build_qa/local-tools-1226/gams.exe)，使用 C++20、MSVC 2022、Qt 6.8.1、CMake Ninja Release、GoogleTest 1.15.2 和 Windows 平台插件。测试采用临时配置和合成程序。保留[构建脚本](../../build_qa/local-tools-1226/build.cmd)、[测试目标配置](../../build_qa/local-tools-1226/focus.cmake)、[测试脚本](../../build_qa/local-tools-1226/test.ps1)和[构建日志](../../build_qa/local-tools-1226/verify-build.log)。

从项目根目录执行。测试目标仅编入 desktop、map_editor 和 editor_layout 的测试源文件，运行时再按用例名筛选。前两轮在未放入真实工具的独立测试目录执行。

~~~powershell
$d = 'build_qa/local-tools-1226'
& "$d/build.cmd" gams_mock_csg gams gams_ui_tests
$env:QT_STYLE_OVERRIDE = 'Fusion'
& "$d/test.ps1" verify 'Desktop.LocalCompiler*:Desktop.CompilerConfigurationProbesPendingSelectionWithoutSaving:Desktop.CounterStrikeDefaultsAndAdvancedSingleStageOverrides:Desktop.HltoolsX64SelectionSurvivesRestartAndProbesAllStages:Desktop.SwitchProfileLoadsItsToolsAndOnlyCommitsOnApply:Desktop.BundledGameDefinitionsLoadOnStartupAndSwitch:Desktop.ManagedCompilerActivationPersistsAndPreservesLaterOverrides:Desktop.CompilerResourcesFollowApplyActivationAndRestart:CompileOptions.Detects*:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.LocalizedManualPreservesCommandsAndResourceNames'
& "$d/test.ps1" verify150 'Desktop.LocalCompiler*' 1.5
~~~

## 实测

- 100% 缩放 15/15 通过，13053 ms。[日志](../../build_qa/local-tools-1226/verify.log) · [XML](../../build_qa/local-tools-1226/verify.xml)
- 150% 缩放复测本地工具组的两种操作，2/2 通过，3726 ms。[日志](../../build_qa/local-tools-1226/verify150.log) · [XML](../../build_qa/local-tools-1226/verify150.xml) · [窗口](../../build_qa/local-tools-1226/verify150/add-local.png)
- 新配置主列表只有 SDHLT 和 HLTools，默认 SDHLT。高级选择另含「跟随主工具组」。旧配置中显式保存的工具组按稳定名称恢复，旧版非 CS 配置只保存本地工具路径时沿用 ZHLT。检查架构、资源同步、取消、应用、重开及五语手册。合成测试工具不在新配置中出现。
- 仅登记模拟 VHLT 的 hlvis.exe，确认无效目录无法添加，登记后主工具组与四阶段可选，当前选择不变。仅为 VIS 启用后重开，确认主工具组仍为 SDHLT，再验证可改用 VHLT 作为主工具组。每种本地工具组记一个常用目录。登记只查匹配的程序名，ZHLT 和 VHLT 程序名可能相同，实际版本由「检测编译器」核对。
- 使用模拟 ZHLT 四阶段验证缺少 RAD 时不能整套切换，完整检测后可设为主工具组并重置单阶段覆盖。混合参数识别复测通过。
- 核对 CMake 的内置工具目标、services/updates/feed.cpp 及 compiler_install.cpp，现有更新范围仅 SDHLT 和 HLTools。未修改在线更新源。
- 前两轮结束后，从项目本机 build_release/publish-beta26/verified-final/GAMS-0.1.0-beta.26-win-x64/compiler-toolsets 向新测试目录首次复制 hltools、sdhlt、UPSTREAM.txt 和 shared 下的 sdhlt.fgd、sdhlt.wad。按[版本记录](../../build_qa/local-tools-1226/compiler-toolsets/UPSTREAM.txt)为 SDHLT 1.2.0 和 HLTools 1.27.0。25 个文件逐个对照 SHA-256 一致，保留原许可证和通知。[文件清单](../../build_qa/local-tools-1226/builtin-verified.txt)
- 工具就位后用以下命令仅复查设置界面和模拟单阶段添加，1/1 通过。截图中「使用内置工具组」可用，配套 FGD、WAD 路径可见。[设置界面](../../build_qa/local-tools-1226/settings/compiler-defaults.png) · [本地添加](../../build_qa/local-tools-1226/settings/add-local.png) · [日志](../../build_qa/local-tools-1226/settings.log) · [XML](../../build_qa/local-tools-1226/settings.xml)

~~~powershell
& "$d/test.ps1" settings 'Desktop.LocalCompilerRegistrationKeepsMainAndWorksForASingleStage'
~~~

## 清理

保存报告后核对项目绝对路径、目录联接和文件占用，逐个清理本轮生成的 418 个中间文件，包括对象文件、静态库、生成的着色器、临时发布副本和缓存。目录文件长度合计由 615,240,120 降为 101,205,138 字节，实测释放 514,034,982 字节（490.22 MiB）。保留测试版、工具、运行依赖、脚本、报告、日志与截图，复核 16 个文件链接。

## 未验证范围

未运行真实编译器或编译真实地图，未启动游戏或 HLDS。未在线下载、安装更新、替换现有编译器或验证 x86。未做性能估算、回归、打包及发布。
