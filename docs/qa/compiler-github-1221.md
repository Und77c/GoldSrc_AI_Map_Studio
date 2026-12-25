# SDHLT 与 HLTools 内置版本更新专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-compiler-github-1221) · [程序摘要](../../build_qa/compiler-github-1221/hash.log) · [配置](../../build_qa/compiler-github-1221/config.log) · [最终构建](../../build_qa/compiler-github-1221/rebuild3.log)

## 实测

基线为 56a1d5b 及工作区原有改动。使用 Windows x64、MSVC 19.44、Qt 6、Ninja Release、GoogleTest。构建未指定第三方工具目录。没有下载或替换真实编译器。

- [更新服务 10 项通过](../../build_qa/compiler-github-1221/unit.log)。检查签名清单兼容性，正式版与预发布区分，数字版本排序，仓库、文件名、长度与摘要，模拟 ZIP 的四阶段检测和资源查找。验证损坏、缺阶段、错误版本、取消、回退版本、越界记录。内置目录在提交前仍指向原版，提交后切换，更新文件缺失时可回到随包工具。
- [桌面 3 项通过](../../build_qa/compiler-github-1221/ui.log)。用无效的下载协议触发失败，在测试进程内拦截打开发布页的请求并检查地址。模拟下载目录里有旧文件和只写入 64 字节的新文件，等待 1.6 秒后均未安装。补齐带有 ` (1)` 后缀的 ZIP 后，自动校验、更新内置目录，保留原 ZIP。另测本地编译器应用与取消，以及旧版托管配置的单阶段覆盖。
- [联网入口 1 项通过](../../build_qa/compiler-github-1221/metadata-ui.log)。只查看帮助菜单中的在线安装入口。另用 Invoke-RestMethod 读取 [SDHLT](https://api.github.com/repos/seedee/SDHLT/releases/latest) 和 [HLTools](https://api.github.com/repos/speedrun-16/hltools/releases/latest) 的发布信息。检查时 Windows 包分别为 v1.3.1（3,030,448 字节）和 v1.26.0（1,188,463 字节），API 中的 SHA-256 与 [内嵌清单](../../services/updates/compilers.json) 一致。
- [启动自检退出码 0](../../build_qa/compiler-github-1221/smoke.log)。未运行全量回归、打包、发布或启动游戏。

## 复现

使用新的项目内测试目录。联网项只请求发布信息，合成编译器来自本项目的 mock.cpp。

```powershell
$b='build_qa/compiler-github-repeat'
New-Item -ItemType Directory "$b/tmp"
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
cmake --build $b -j 8 --target gams gams_update_tests gams_ui_tests
& "$b/gams_update_tests.exe" '--gtest_filter=CompilerInstall.*:GitHubRelease.CompilerAssets*:ReleaseFeed.ChecksSignatureAndParsesBothChannels'
& "$b/gams_ui_tests.exe" '--gtest_filter=Desktop.CompilerBrowserFallback*:Desktop.ManagedCompilerActivation*:Desktop.LocalCompilerUpdate*'
$env:GAMS_LIVE_COMPILER_UPDATE_UI='1'
& "$b/gams_ui_tests.exe" '--gtest_filter=Desktop.PublishedCompilerInstallActions'
& "$b/gams.exe" --smoke-test
```

## 未验证项

未实测真实第三方 ZIP、真实浏览器保存或弱网超时、实际编图、原生 x86、长时间定时检查及多进程竞争。未进行性能估算。上游未提供合规 ZIP 或摘要时使用界面标明的已知版本。初次通过更新器安装需用户发起，此后默认自动跟进。旧版目录保留，可能增加磁盘占用。

## 清理

保留报告、日志、测试版及运行所需文件。已生成[本轮可重建文件清单](../../build_qa/compiler-github-1221/rebuildable.csv)。

[清理结果](../../build_qa/compiler-github-1221/cleanup.log)已核对清单摘要、路径及父目录、链接属性、大小、时间戳与独占打开条件。逐项清理本轮中间文件、测试程序和缓存共 472 个，按文件长度合计 605,350,852 字节（577.31 MiB），清单剩余 0 项。[清理后启动](../../build_qa/compiler-github-1221/after-clean.log)退出码 0，程序 SHA-256 未变。
