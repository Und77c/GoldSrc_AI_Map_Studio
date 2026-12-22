# 2026-12-21 · MAP 与 WAD 备份保留数量专项

## 条件

以 `56a1d5b` 与本机已有修改为基线。[开始状态](../../build_qa/backup-keep-1221/baseline.txt) 有 134 个已修改文件、86 个未跟踪文件，暂存区为空。保留了原有改动。Windows x64，MSVC 2022 19.44.35228，C++20，Qt 6.8.1，CMake + Ninja Release，GoogleTest 1.15.2。仅在独立 QA 目录编译。测试用临时合成数据、项目固定样例及隔离的用户设置。

[测试版](../../build_qa/backup-keep-1221/gams.exe) 的 SHA-256 为 `1DB02D2AA3C12B0C25CDC1D6A53847D6F61351BDA4DA396768B6DE6391706396`。[设置截图](../../build_qa/backup-keep-1221/final.png) 取自测试版同一构建的界面测试。

## 实测

- [核心专项](../../build_qa/backup-keep-1221/final-core.log) 4 项通过。核对备份名称和内容，确认相同长度但内容变化的文件保留。覆盖连续保存和撤销、写入失败后的 MAP 与 WAD 还原、目标发生变化时停止合并。未完成的保存不会登记备份。
- [桌面专项](../../build_qa/backup-keep-1221/final-ui.log) 6 项通过。F2 → 杂项 → 备份默认各 5 份，关掉自动保存仍可修改，应用生效、取消不写入。首次保存后 Ctrl+S 直接保存原地图，状态栏显示备份路径。
- 分别设 MAP 为 2、WAD 为 1，连续 5 次重开同一地图、增加固体和纹理、保存。逐次比对备份字节，编号复用后仍留下最新的 2 份 MAP 和 1 份 WAD。其他地图和 `.source.bak` 保持原样。
- 将 MAP 设为 0，生成的 6 份备份都保留。调到 1 后，最早可清理文件被占用时提示，解除占用并再次备份后只剩最新 1 份受管备份。另有手工备份和被编辑过的旧备份，均保留。
- 旧版 OpenGL 设置下，切换 MAP 和进入 F5 使用 Vulkan，设备为 NVIDIA GeForce RTX 5070。[文件扫描](../../build_qa/backup-keep-1221/modules.log) 未检出 OpenGL 模块。[四种翻译](../../build_qa/backup-keep-1221/i18n.log) 的 JSON 均可解析。

## 构建和复测

[初次配置](../../build_qa/backup-keep-1221/config.log) 后，在实现尚未齐全时[预编译](../../build_qa/backup-keep-1221/build.log) 出现两个未解析的备份函数。补齐后[重新编译](../../build_qa/backup-keep-1221/verify-build.log)，[核心](../../build_qa/backup-keep-1221/verify-core.log) 和 [界面](../../build_qa/backup-keep-1221/verify-ui.log) 首轮通过。

随后复用 WAD 的内容摘要，调整了保存对象的字段。[增量构建](../../build_qa/backup-keep-1221/checked-build.log) 只重新编译部分源文件，使用旧头文件布局的调用方读取了错误的备份路径。[核心 1 项](../../build_qa/backup-keep-1221/checked-core.log) 和 [界面 2 项](../../build_qa/backup-keep-1221/checked-ui.log) 失败。检查发现 Ninja 中 MSVC 包含文件前缀与实际输出不一致。修改编译诊断选项触发所有目标的源文件重编译，保持测试和断言不变。[最终配置](../../build_qa/backup-keep-1221/final-config.log) 使用项目指定的 Vulkan 头文件目录。[最终构建](../../build_qa/backup-keep-1221/final-build.log) 后重跑上述 10 项。构建日志仍有局部变量隐藏类成员的 C4458 警告，如 `editor_window.cpp` 中的 `issues` 和 `map_editor.cpp` 中的 `camera`。

## 复现命令

在项目根目录执行。下列命令把本轮目录名加上 `-repeat` 后缀，以保留现有测试版。

```powershell
$b='build_qa/backup-keep-1221-repeat'
New-Item -ItemType Directory -Force -Path "$b/tmp" | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:GAMS_BACKUP_SCREENSHOT="$pwd/$b/final.png"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo /diagnostics:column" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams_tests gams gams_ui_tests
& "$b/gams_tests.exe" '--gtest_filter=MapCopy.BackupRetention*:MapCopy.DirectSaveBacksUpEveryChangedRevisionAndRetainsUndo:MapCopy.DirectSaveRestoresMapAndWadOnFailedInstall:MapCopy.MergeWadChecksDestinationAgainAndRollsBackOnFailedMap'
& "$b/gams_ui_tests.exe" '--gtest_filter=Desktop.AutosaveAndViewportPreferencesApplyAndCancel:Desktop.ConfigurationPagesAndApplyCancel:CopyDesktop.BackupLimits*:CopyDesktop.FirstSave*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
```

## 边界与未验证项

保留记录按本机用户和文件路径区分。手工备份、旧版未登记的文件、丢失记录或内容有变的文件都不自动删除。调低上限后，等对应文件下次成功生成备份再清理。自动恢复和导出副本单独管理。未测试真实地图、网络盘、磁盘写满、断电、多进程同时保存或极大量备份。未运行完整回归、游戏、HLDS、真实地图编译或打包发布。未估算长期磁盘占用。

## 清理

已按本轮独立工作区生成[可重建文件清单](../../build_qa/backup-keep-1221/rebuildable.csv)。保留测试版、依赖、报告、截图和日志。

写入报告并核验链接后，按绝对路径、大小和修改时间逐项复核，排除重解析点。共删除 492 个编译中间文件、缓存和临时测试程序，按文件长度实测合计 647,017,695 字节（617.04 MiB），清单残留 0。测试版摘要未变。[结束状态](../../build_qa/backup-keep-1221/final-status.txt) 对比基线新增备份管理源文件、头文件及本报告。暂存区为空，`git diff --check` 通过。
