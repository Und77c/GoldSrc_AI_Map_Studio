# SDHLT 和 HLTools 共用 sdhlt.wad · 2026-12-21

[Windows x64 测试版](../../build_qa/shared-wad-1221/gams.exe) · [共享 WAD](../../build_qa/shared-wad-1221/compiler-toolsets/shared/sdhlt.wad) · [文件摘要](../../build_qa/shared-wad-1221/hash.log)

## 实测

基线为 56a1d5b 和工作区已有改动，未暂存。Windows x64、MSVC 19.44、Qt 6、Ninja Release、GoogleTest。以合成数据和项目的模拟工具验证。

- 用原实现链接新断言，复现 [CSG 缺少开关的 3 项失败](../../build_qa/shared-wad-1221/before-core.log)和 [WAD 选择的 1 项失败](../../build_qa/shared-wad-1221/before-ui.log)。编辑器曾同时加载其他工具 WAD，SDHLT 还会优先使用自己目录里的副本。
- [核心 4 项通过](../../build_qa/shared-wad-1221/core.log)。检查普通及专家参数、仅更新实体、重复和大写开关、其他家族及其他阶段。用模拟 CSG 检查编译副本、原图、阶段单独指定、同名 WAD、实际命令记录和快照重跑。模拟旧记录的命令没有该参数，重跑仍保留原命令。
- [桌面 3 项通过](../../build_qa/shared-wad-1221/ui.log)。共享目录和两套本地文件同时存在时只选共享 WAD。共享资源缺失时检查本地回退、无 WAD、FGD 区分、应用配置与重新打开，以及参数列表。
- [内置资源 1 项通过](../../build_qa/shared-wad-1221/upd.log)。共享目录缺失，使用模拟更新安装的 SDHLT 资源，验证无效目录标记不能引出其他文件。
- [CMake 资源检查通过](../../build_qa/shared-wad-1221/layout.log)。两套输入各有一个不同的同名 WAD，输出只有共享目录一份，摘要与 SDHLT 输入相同。检查生成的安装脚本只有一条共享 WAD 规则。未执行安装。
- [配置](../../build_qa/shared-wad-1221/config.log) · [初始构建](../../build_qa/shared-wad-1221/build.log) · [中间构建](../../build_qa/shared-wad-1221/rebuild.log)的 Qt 比较重载错误已通过显式转换为数组解决 · [修正构建](../../build_qa/shared-wad-1221/final-build.log) · [最终构建](../../build_qa/shared-wad-1221/checked-build.log)。

测试结束后，从项目已有 beta.23 x64 验证目录的共享资源复制一份 `sdhlt.wad` 到新测试版并核对 SHA-256。原文件未改动。没有复制、下载、安装或替换真实编译器。

## 复现

项目根目录运行，使用未占用的测试目录。下列命令复现当前实现的专项验证。

```powershell
$b='build_qa/shared-wad-repeat'
New-Item -ItemType Directory "$b/tmp" -ErrorAction Stop | Out-Null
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
cmake --build $b -j 6 --target gams gams_ui_tests gams_tests gams_update_tests
& "$b/gams_tests.exe" '--gtest_filter=Adapter.NullifyTriggerIsOnlyDefaultForUnifiedHltoolsCsg:Adapter.ExpertMapTemplateUsesOneFamilySpecificInput:CompilerBuild.ToolWad*'
& "$b/gams_update_tests.exe" '--gtest_filter=CompilerInstall.SdhltDefaultUsesNewResourcesAndRejectsEscapingMarker'
& "$b/gams_ui_tests.exe" '--gtest_filter=Desktop.CompilerResourcesSelectOnlyTheMatchingPair:Desktop.CompilerResourcesFollowApplyActivationAndRestart:CompileOptions.FullParameterListsKeepStageAndFamilyFlagsSeparate'
$qa=$b
$b="$qa/layout"
New-Item -ItemType Directory "$b/synthetic/sd/tools","$b/synthetic/hl" -ErrorAction Stop | Out-Null
Set-Content "$b/synthetic/sd/tools/sdhlcsg.exe" -Value 'dummy' -NoNewline
Set-Content "$b/synthetic/hl/hltools.exe" -Value 'dummy' -NoNewline
Copy-Item 'tests/fixtures/room/grid.wad' "$b/synthetic/sd/tools/SDHLT.WAD"
Copy-Item 'tests/fixtures/wad/workshop.wad' "$b/synthetic/hl/sdhlt.wad"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON "-DGAMS_BUNDLED_SDHLT_DIR=$pwd/$b/synthetic/sd" "-DGAMS_BUNDLED_HLTOOLS_DIR=$pwd/$b/synthetic/hl" *> "$qa/layout.log"
if($LASTEXITCODE){Get-Content "$qa/layout.log" -Tail 12; exit 1}
cmake --build $b --target gams_bundle_sdhlt gams_bundle_hltools gams_bundle_tool_wad *>> "$qa/layout.log"
if($LASTEXITCODE){Get-Content "$qa/layout.log" -Tail 10; exit 1}
$wads=@(Get-ChildItem "$b/compiler-toolsets" -Recurse -File -Filter '*.wad')
$install=@(Select-String -LiteralPath "$b/cmake_install.cmake" -Pattern 'file\(INSTALL.*sdhlt\.wad')
$wads.FullName, $install.Line | Out-File -Append "$qa/layout.log"
if($wads.Count -ne 1 -or $wads[0].Directory.Name -ne 'shared' -or (Get-FileHash $wads[0].FullName).Hash -ne (Get-FileHash 'tests/fixtures/room/grid.wad').Hash -or $install.Count -ne 1 -or $install.Line -notmatch 'compiler-toolsets/shared'){throw 'unexpected WAD layout'}
'PASS: one shared sdhlt.wad, identical to SD fixture, one shared install rule.' | Out-File -Append "$qa/layout.log"
Get-Content "$qa/layout.log" -Tail 4
```

## 未验证项

未使用真实地图或第三方编译器做实编，未验证游戏内触发器效果、旧版 HLTools 参数兼容性、x86 或整套回归。启动前仍探测最终命令，工具拒绝选项时会报错。未启动游戏或 HLDS，未打包、发布或估算性能。

## 清理

已按[生成文件清单](../../build_qa/shared-wad-1221/cleanup.csv)逐项核实并清理 563 个编译中间文件、测试程序、合成目录中的文件和缓存，删除文件长度合计 651,052,716 字节（620.9 MiB）。保留测试版、运行依赖、共享 WAD 和报告引用的日志。此数按文件长度统计，未测磁盘分配块变化。
