# 高级工具组设置的四行执行文件 · 2026-12-26

## 环境与复现

基线 cdc7f4c。开工前 92 个跟踪文件有修改、37 个未跟踪项，暂存区为空。保留已有修改与先前测试版。在 build_qa/four-paths-1226 独立构建 [Windows x64 测试版](../../build_qa/four-paths-1226/gams.exe)，使用 C++20、MSVC 2022、Qt 6.8.1、CMake Ninja Release、GoogleTest 1.15.2、Windows 平台插件与 Fusion 样式。测试使用临时配置、合成数据与模拟程序。

[构建脚本](../../build_qa/four-paths-1226/build.cmd) · [桌面测试源文件筛选](../../build_qa/four-paths-1226/focus.cmake) · [测试脚本](../../build_qa/four-paths-1226/test.ps1) · [构建日志](../../build_qa/four-paths-1226/verify-build.log)

从项目根目录运行，UI 测试仅编入 desktop、map_editor、editor_layout 三个测试源文件并按以下用例名筛选。先在没有真实工具的独立目录完成专项验证。

~~~powershell
$d = 'build_qa/four-paths-1226'
& "$d/build.cmd" gams_mock_csg gams gams_ui_tests
$env:QT_STYLE_OVERRIDE = 'Fusion'
& "$d/test.ps1" verify 'Desktop.FourProgramPaths*:Desktop.RunMapUsesConfiguredProgramsAndOpensFailedStageLogs:Desktop.AutomaticCompiler*:Desktop.LocalCompiler*:Desktop.ConfigurationPagesAndApplyCancel:Desktop.CompilerConfigurationProbesPendingSelectionWithoutSaving:Desktop.CounterStrikeDefaultsAndAdvancedSingleStageOverrides:Desktop.HltoolsX64SelectionSurvivesRestartAndProbesAllStages:Desktop.SwitchProfileLoadsItsToolsAndOnlyCommitsOnApply:Desktop.BundledGameDefinitionsLoadOnStartupAndSwitch:Desktop.ManagedCompilerActivationPersistsAndPreservesLaterOverrides:Desktop.CompilerResourcesFollowApplyActivationAndRestart:CompileOptions.Detects*:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.LocalizedManualPreservesCommandsAndResourceNames'
& "$d/test.ps1" verify150 'Desktop.AutomaticCompilerPages*:Desktop.CounterStrikeDefaultsAndAdvancedSingleStageOverrides:Desktop.FourProgramPaths*' 1.5
~~~

## 实测

- 100% 缩放下 19/19 通过，用时 18698 ms。[日志](../../build_qa/four-paths-1226/verify.log) · [XML](../../build_qa/four-paths-1226/verify.xml) · [四行界面](../../build_qa/four-paths-1226/verify/advanced.png)
- 150% 缩放下复测页面、单阶段覆盖和混合识别，3/3 通过，用时 4272 ms。[日志](../../build_qa/four-paths-1226/verify150.log) · [XML](../../build_qa/four-paths-1226/verify150.xml) · [截图](../../build_qa/four-paths-1226/verify150/advanced.png)
- 点高级设置后四行同时显示，各有浏览按钮。无工具组、目录、位数下拉或阶段标签。LIGHT 保存为 RAD。主页面保留检测及输出，返回仍保留编辑。逐行修改和清空、重置与取消、切换配置和重启后回读均按预期。截图中的路径只写入测试临时配置。
- 混合测试用带空格的目录和带引号的 Windows 路径，依次指定模拟 sdhlcsg.exe、hlbsp.exe、hlvis.exe 和 hltools.exe。F9 识别 SDHLT、VHLT、ZHLT 和统一版 HLTools，并分别显示对应参数。另验证统一版四阶段复用一个程序、缺失文件诊断及 CSG 配套 FGD/WAD 加载。合成构建检查通过故意指定缺失输出验证阶段失败日志。
- 修改用户界面相关的原测试，使其直接编辑执行文件。同步五种语言手册和文件选择过滤器。已检查 Git 差异和空白字符。

## 清理

先保留报告，确认项目路径、目录联接、清单及文件占用后，逐个清理本轮 418 个对象文件、静态库、着色器中间文件、临时发布副本与缓存。目录文件长度合计由 615,264,779 降到 101,699,696 字节，实测释放 513,565,083 字节（489.77 MiB）。保留测试版、工具、运行依赖、日志、脚本、XML 和截图，复核报告的 17 个链接。

## 测试版及边界

在全新工具目录中首次复制本项目 build_release/publish-beta26/verified-final/GAMS-0.1.0-beta.26-win-x64/compiler-toolsets 内的 hltools、sdhlt、UPSTREAM.txt 和 shared 中的 sdhlt.fgd、sdhlt.wad。[版本记录](../../build_qa/four-paths-1226/compiler-toolsets/UPSTREAM.txt)为 HLTools 1.27.0、SDHLT 1.2.0。25 个文件逐一核对 SHA-256 一致，保留上游许可和[校验清单](../../build_qa/four-paths-1226/builtin-verified.txt)。

~~~powershell
& "$d/test.ps1" settings 'Desktop.AutomaticCompilerPagesPreserveSettingsUntilExplicitReset'
~~~

工具就位后仅复测配置页面，1/1 通过。[日志](../../build_qa/four-paths-1226/settings.log) · [XML](../../build_qa/four-paths-1226/settings.xml) · [主页面](../../build_qa/four-paths-1226/settings/automatic.png) · [高级设置](../../build_qa/four-paths-1226/settings/advanced.png)

未在真实 32 位 Windows 上运行，未实际运行真实编译器、编译真实地图、启动游戏或 HLDS。非标准改名的程序未逐一验证。未做性能估算、回归、打包和发布。
