# 内置编译器自动选择与自定义页面 · 2026-12-26

## 条件与复现

开工基线 cdc7f4c，工作区原有 89 个跟踪文件修改、36 个未跟踪项，无暂存。保留已有修改和先前测试版。仅在 build_qa/auto-tools-1226 构建 [Windows x64 测试版](../../build_qa/auto-tools-1226/gams.exe)，MSVC 2022、C++20、CMake Ninja Release、Qt 6.8.1、GoogleTest 1.15.2、Windows 平台插件与 Fusion 样式。使用临时设置、合成 PE 文件头和模拟编译器。

保留[构建脚本](../../build_qa/auto-tools-1226/build.cmd)、[桌面测试目标配置](../../build_qa/auto-tools-1226/focus.cmake)、[测试脚本](../../build_qa/auto-tools-1226/test.ps1)、[编译器测试构建日志](../../build_qa/auto-tools-1226/first-build.log)与[最终构建日志](../../build_qa/auto-tools-1226/verify-build.log)。桌面目标仅编入 desktop、map_editor 和 editor_layout 三个测试源文件，执行再按名称筛选。以下命令在项目根目录运行。先在没有真实工具的独立测试目录完成合成验证。

~~~powershell
$d = 'build_qa/auto-tools-1226'
& "$d/build.cmd" gams_mock_csg gams gams_ui_tests gams_update_tests
$env:QT_STYLE_OVERRIDE = 'Fusion'
& "$d/test.ps1" verify 'Desktop.AutomaticCompiler*:Desktop.LocalCompiler*:Desktop.ConfigurationPagesAndApplyCancel:Desktop.CompilerConfigurationProbesPendingSelectionWithoutSaving:Desktop.CounterStrikeDefaultsAndAdvancedSingleStageOverrides:Desktop.HltoolsX64SelectionSurvivesRestartAndProbesAllStages:Desktop.SwitchProfileLoadsItsToolsAndOnlyCommitsOnApply:Desktop.BundledGameDefinitionsLoadOnStartupAndSwitch:Desktop.ManagedCompilerActivationPersistsAndPreservesLaterOverrides:Desktop.CompilerResourcesFollowApplyActivationAndRestart:CompileOptions.Detects*:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:EditorLayoutTest.LocalizedManualPreservesCommandsAndResourceNames'
& "$d/test.ps1" verify150 'Desktop.AutomaticCompiler*:Desktop.CounterStrikeDefaultsAndAdvancedSingleStageOverrides' 1.5
$env:PATH = "$pwd\.deps\bin;$env:PATH"
$env:TEMP = (Resolve-Path "$d/tmp").Path
$env:TMP = $env:TEMP
& "$d/gams_update_tests.exe" '--gtest_filter=CompilerInstall.BundledDefaultsRequireACompleteToolsetForTheChosenFamily:CompilerInstall.SelectsWin64AndKeepsSharedResources' "--gtest_output=xml:$d/units.xml" *> "$d/units.log"
~~~

## 实测结果

- 100% 缩放，17/17 项通过，13796 ms。[日志](../../build_qa/auto-tools-1226/verify.log) · [XML](../../build_qa/auto-tools-1226/verify.xml)
- 150% 缩放，换页、位数和阶段覆盖 3/3 项通过，3313 ms。[日志](../../build_qa/auto-tools-1226/verify150.log) · [XML](../../build_qa/auto-tools-1226/verify150.xml) · [自定义页](../../build_qa/auto-tools-1226/verify150/advanced.png)
- 模拟工具组完整性与 Win64 资源解析 2/2 项通过，363 ms。[日志](../../build_qa/auto-tools-1226/units.log) · [XML](../../build_qa/auto-tools-1226/units.xml)
- 首轮扩展验证中有 1 项失败。HLTools 的配套 FGD 加入 15 个额外点类，配置页的两个合成 FGD 样例读到 17 项。该用例改为明确选用模拟工具组以隔离配套定义，保留原来对两项和默认类的断言。[首次日志](../../build_qa/auto-tools-1226/precheck.log) · [定位后复测](../../build_qa/auto-tools-1226/layout.log)。另行验证加载默认工具组时的游戏和编译器 FGD 列表。
- 测试模拟 i386、x86_64 和 arm64 的架构名称。用仅含 PE 标头的合成文件模拟同时存在 x86 与 x64 的情况，逐阶段核对 32 位选 SDHLT x86、64 位选 HLTools x64，HLTools 缺失或机器类型不符时优先使用完整的 SDHLT x64。用模拟工具验证完整和缺少 RAD 的目录、混合阶段检测及参数、游戏配置切换和旧路径保留。
- 点高级设置时主页面隐藏，切换到自定义主工具组和 CSG、BSP、VIS、LIGHT（RAD）标签。无独立的本地选择入口。核对窗口大小不变、返回保留输入、恢复自动选择清除覆盖、取消不写入和确认后重新打开。自动规则适用于新配置和没有自定义项的旧默认配置，手动路径和单阶段设置优先。

## 测试版核对

合成验证后，向本轮空白工具目录复制项目内 build_release/publish-beta26/verified-final/GAMS-0.1.0-beta.26-win-x64/compiler-toolsets 下的 hltools、sdhlt、UPSTREAM.txt 及 shared 中的 sdhlt.fgd、sdhlt.wad。保留说明及许可证。按[来源记录](../../build_qa/auto-tools-1226/compiler-toolsets/UPSTREAM.txt)，版本为 HLTools 1.27.0 和 SDHLT 1.2.0，25 个文件逐一比对 SHA-256 一致。[文件清单](../../build_qa/auto-tools-1226/builtin-verified.txt)

~~~powershell
& "$d/test.ps1" settings 'Desktop.AutomaticCompilerPagesPreserveSettingsUntilExplicitReset'
~~~

仅打开配置窗口并操作临时设置，1/1 通过。[日志](../../build_qa/auto-tools-1226/settings.log) · [XML](../../build_qa/auto-tools-1226/settings.xml)。在本机 x64 下，[主页面](../../build_qa/auto-tools-1226/settings/automatic.png)显示自动选择 HLTools x64、配套 FGD 和共享 WAD。[高级页面](../../build_qa/auto-tools-1226/settings/advanced.png)示例只覆盖 VIS，路径为测试输入。

## 清理

保存报告后核实项目路径、目录联接、文件清单及占用，逐个清理本轮生成的 423 个对象文件、静态库、临时发布副本、着色器中间文件和缓存。目录内文件长度合计由 617,536,686 降至 102,433,228 字节，实测释放 515,103,458 字节（491.24 MiB）。保留测试版和运行依赖、工具文件、报告、脚本、日志、XML 与截图。复核 21 个报告链接。

## 未验证

没有在真实 32 位 Windows、WOW64 或 ARM 设备上运行，未测试真实编译器运行、真实地图、游戏或 HLDS。未在线更新或更换现有编译器，未做性能估算、回归、打包和发布。
