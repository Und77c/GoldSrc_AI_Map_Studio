# 2026-12-21 · Ctrl+S 直接保存与原图备份

## 环境与范围

Windows x64，MSVC 19.44.35228，C++20，Qt 6.8.1，Ninja Release，GoogleTest 1.15.2。基线为 `56a1d5b`，保留工作区已有 123 个变更文件和 85 个未跟踪文件，暂存区为空。[起始状态](../../build_qa/map-save-1221/baseline.txt) · [起始差异](../../build_qa/map-save-1221/diff-start.txt)

仅在独立 QA 工作区编译。使用临时合成数据、项目房间样例副本和 Mock 构建工具。[测试版（已清理）](refine-1224.md#archive-map-save-1221) SHA-256 为 `010D4B0BCA991F1FE901F3E1DAA3DB7708737C17D7404D63207CC7E51997E5D8`。

## 实测 16/16 通过

- [核心日志](../../build_qa/map-save-1221/checked-core.log) 9/9。[专项用例](../../tests/unit/map_copy.cpp) 验证固体结构修改、连续保存时按编号保留备份、无变化不重复备份、撤销重做、保存后差异基线、后台快照与较新版本隔离。外部修改、占用、硬链接和错误目标不会被覆盖。故意损坏临时 MAP，验证更新失败后 MAP 与 WAD 均逐字节恢复，重试后两份备份与原始内容相同。
- [界面日志](../../build_qa/map-save-1221/checked-ui.log) 7/7。[首次保存](../../tests/integration/map_copy.cpp) 选择文件名后，再加一个固体按 Ctrl+S 无需再选路径，状态栏显示备份。撤销后模拟外部改动，弹出警告且原文件未被覆盖。[多标签用例](../../tests/integration/editor_layout.cpp) 验证 Ctrl+S 只更新活动地图，Ctrl+Shift+S 另存后切换到新路径，Mock F9 使用所选标签的快照。[自定义纹理](../../tests/integration/editor_materials.cpp) 验证合并、重名、损坏包保护、移除后不重新引入旧包和独立恢复副本。
- 旧 OpenGL 设置下，两张 MAP 的 3D 视图和 F5 实测 Vulkan，设备 NVIDIA GeForce RTX 5070。[构建目录扫描](../../build_qa/map-save-1221/modules.log) 的 `*opengl*` 文件数为 0。四个界面翻译 JSON 均可解析。
- [配置](../../build_qa/map-save-1221/config.log) · [初次构建](../../build_qa/map-save-1221/build.log) · [首轮核心](../../build_qa/map-save-1221/verify-core.log) · [首轮界面](../../build_qa/map-save-1221/verify-ui.log)。首轮 12 项通过。消除新增变量遮蔽警告时有两处未同步改名，[中间构建](../../build_qa/map-save-1221/final-build.log) 失败。修正两处调用后[最终构建](../../build_qa/map-save-1221/checked-build.log) 通过，仍有原有的 `editor_window.cpp` 中 issues 遮蔽成员警告。

## 复现命令

在项目根目录运行 PowerShell，使用独立测试目录。

```powershell
$b='build_qa/map-save-1221'
New-Item -ItemType Directory -Force "$b/tmp" | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:VSLANG=1033
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams_tests gams gams_ui_tests
& "$b/gams_tests.exe" '--gtest_filter=MapCopy.DirectSave*:MapCopy.RefusesExistingSourceAliasesAndGameTree:MapCopy.VerificationFailureLeavesHistoryAndLastSavedMarkerIntactForRetry:MapCopy.MergeWad*:MapCopy.OnlyCompletedForkExportUpdatesTheSameSessionAndLeavesNewEditsDirty'
& "$b/gams_ui_tests.exe" '--gtest_filter=CopyDesktop.FirstSave*:EditorLayoutTest.MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow:EditorMaterials.MapWad*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
Get-ChildItem $b -Recurse -File -Filter '*opengl*' | Measure-Object
```

## 边界与未验证项

直接保存只用于已打开的可写原生 MAP。首次保存、导入转换、练习图及游戏目录或只读源文件走选择新路径流程。备份与自动恢复副本分开保留，备份不自动轮换删除。更新过程先将核验后的原文件移至备份位置，再独占发布临时文件。断电、强制结束进程或其他程序抢占路径时可能需要用备份手动还原。未模拟这些情形、网络盘、磁盘写满、各类导入格式和大地图拖动中的异步快捷键。未使用真实地图、游戏或真实编译器，未做全量回归、打包或发布。无性能估算。

## 清理

[本轮生成清单](../../build_qa/map-save-1221/rebuildable.csv) 仅包括在独立工作区内核验过的可重建文件。保留测试版及依赖、测试源码、日志和报告。

核验绝对路径、重解析点、大小和时间戳后，清理 491 个中间文件、测试工具及临时缓存，按文件长度实测合计 645,832,790 字节（615.91 MiB）。清单残留 0，测试版摘要未变，报告的 17 个引用均可读取。已检查最终 Git 状态和差异，`git diff --check` 通过，暂存区为空。
