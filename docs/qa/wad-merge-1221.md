# 2026-12-21 · 自定义 WAD 合并与备份专项

## 实测环境与结果

Windows x64，MSVC 19.44.35228，Qt 6.8.1，Ninja Release，GoogleTest 1.15.2。基线提交 `56a1d5b`，保留已有的 123 个变更文件、84 个未跟踪文件，开始时暂存区为空。[工作区状态](../../build_qa/wad-merge-1221/baseline.txt) · [差异统计](../../build_qa/wad-merge-1221/diff-start.txt)

[测试版（已清理）](refine-1224.md#archive-wad-merge-1221) 的 SHA-256 为 `937F784C21DF695F7E6678C1DB52367FC68835B2DE10E29301DF6C7F71C7CA97`。使用临时合成地图、图片及项目固定样例，最终 19/19 通过。

- [核心 8/8](../../build_qa/wad-merge-1221/final-core.log) 覆盖目标路径已有未引用的有效 GAMS 包、普通包及损坏包、准备后被替换、已引用自定义文件名、备份命名冲突、后续编辑保护、MAP 写入校验失败时恢复原包以及自动恢复隔离。[MAP 测试](../../tests/unit/map_copy.cpp) 与 [WAD 测试](../../tests/unit/wad.cpp) 核对合并时相同数据去重、同名异图拒绝。
- [桌面 11/11](../../build_qa/wad-merge-1221/final-ui.log) 中的 [自定义图片用例](../../tests/integration/editor_materials.cpp) 重新打开 `123.map`，添加图片后选择原路径，核对旧包逐字节备份、MAP 未改变、合并后草稿仅保留一个声明。无变化再保存不新增备份。再加一张图片和固体，选原路径被拦截，同目录另存后共用三张图片的包，新旧备份分别保留。移除图片后禁止通过原路径把移除的图片合并回来。
- 旧 OpenGL 配置下两张 MAP 的 3D 视图与 F5 实测使用 Vulkan，设备 NVIDIA GeForce RTX 5070。[测试目录扫描](../../build_qa/wad-merge-1221/modules.log) 的 `*opengl*` 文件为 0。四份界面翻译 JSON 均可解析。
- [初次编译](../../build_qa/wad-merge-1221/build.log) 在接口与实现切换时遇到链接错误，配齐实现后[重新构建](../../build_qa/wad-merge-1221/prep-build.log)。首轮 [核心](../../build_qa/wad-merge-1221/verify-core.log) 与 [桌面](../../build_qa/wad-merge-1221/verify-ui.log) 各有一项失败，Windows 临时文件仍持有句柄，无法重新锁定。改用独占创建并关闭文件后再校验移动，[核心](../../build_qa/wad-merge-1221/retry-core.log) 和 [桌面](../../build_qa/wad-merge-1221/retry-ui.log) 18 项通过。最后补充已引用损坏包及较新编辑保护，核实失败发生在 MAP 发布阶段。[配置日志](../../build_qa/wad-merge-1221/config.log) · [最终构建](../../build_qa/wad-merge-1221/final-build.log)。保留既有的 `editor_window.cpp` 局部变量 issues 遮蔽成员警告。

## 复现命令

在项目根目录 PowerShell 中，使用独立 QA 目录。

```powershell
$b='build_qa/wad-merge-1221'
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
& "$b/gams_tests.exe" '--gtest_filter=Wad.ImagePack*:MapCopy.MergeWad*:MapCopy.ImagePack*:MapCopy.RefusesExistingSourceAliasesAndGameTree:MapCopy.RecoveryKeepsOwnCopiesAndBackupPreservesOriginal:MapCopy.NoEditAndLocalEditRoundTripAreByteExact:MapCopy.VerificationFailureLeavesHistoryAndLastSavedMarkerIntactForRetry'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorMaterials.MapWad*:EditorMaterials.RemoveImportedTexture*:EditorMaterials.BrowserConvertsImageToSelectedWadWithoutCreatingBrushes:EditorMaterials.ImageImportChecksTypeAndRoundTripsWaterAndBlueKey:MapEditor.ImportsPngJpegAndBmpIntoAnUntitledDraft:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
Get-ChildItem $b -Recurse -File -Filter '*opengl*' | Measure-Object
```

## 边界及未验证项

GAMS 标记加 SHA-256 校验用于识别格式和内容变化，不能证明作者身份。仅有新图片且导出 MAP 与源文件字节相同时可选回原 MAP。涉及地图编辑仍需另存 MAP。在新目录另存时使用该目录的包，自动恢复不更新原包。已有备份不自动清理。合并通过多次独占重命名完成，断电或强制结束进程可能需要从同目录备份恢复。未实测断电、网络共享、磁盘耗尽、异步移动保存时的原生文件选择框、真实编译器或游戏。未触碰真实地图，未做全量回归、打包或发布。无性能估算。

## 清理

[本轮可重建文件清单](../../build_qa/wad-merge-1221/rebuildable.csv) 仅含独立 QA 工作区内的中间文件、测试工具与缓存。保留测试版及依赖、测试源码、日志和报告。

清理前核验项目内绝对路径、重解析点、长度和修改时间。已清理 491 个文件，按文件长度实测释放 644,991,532 字节（615.11 MiB），清单残留为 0。测试版摘要未改变，报告 18 个引用均可读取。Git 状态及差异已检查，`git diff --check` 通过，暂存区为空。
