# 2026-12-21 · 自定义图片随 MAP 保存

## 范围

在原有工作区 56a1d5b 上保留既有改动，使用独立 [测试版（已清理）](refine-1224.md#archive-map-wad-1221)。Windows x64，MSVC 19.44.35228，Qt 6.8.1，CMake Ninja Release，GoogleTest 1.15.2。仅使用项目测试样例和临时合成数据。日志中的 TMP 和 TEMP 在本轮构建目录内。

## 实测

- [界面专项](../../build_qa/map-wad-1221/focused.log) 10/10。[界面用例](../../tests/integration/editor_materials.cpp) 覆盖导入、水与透明纹理、预览和使用中保护、移除与撤销、重名取消和手填名称、非法名称、保存前目录出现同名文件、临时包丢失及改动。合成 `123.map` 写入相对名 `123.wad`，搬动两者后能重开。重开后移除一张再另存，剩余条目摘要不变。撤销再添加得到三图包，旧文件不变。另选的 `my_tiles.wad` 和原 `123.wad` 可同时重开。
- [核心专项](../../build_qa/map-wad-1221/core.log) 5/5。[WAD 读写](../../tests/unit/wad.cpp) 验证合并前后条目逐字节一致、拒绝重复纹理、截断和校验失败。[MAP 保存](../../tests/unit/map_copy.cpp) 确认无图片时原字节保持，故意损坏临时 MAP 后未留下新的 WAD，自动恢复轮换时保留被换成普通 WAD 的文件。关闭草稿清理临时目录后，恢复副本能独立读取图片。
- 以上界面测试中包含旧 OpenGL 设置的专项。两张地图的 3D 和 F5 输出均为 Vulkan，设备 NVIDIA GeForce RTX 5070。[测试目录扫描](../../build_qa/map-wad-1221/modules.log) 的 `*opengl*` 文件数为 0。四个翻译 JSON 均可解析。
- [首次运行](../../build_qa/map-wad-1221/initial.log) 4/6，两个用例按之前的固定文件名及目录查找图片，改为从草稿声明和导入结果读取。新增测试曾调用私有方法导致[编译失败](../../build_qa/map-wad-1221/save-build.log)，改用带普通 WAD 的合成 MAP 从公开入口打开。[中间复测](../../build_qa/map-wad-1221/save2.log) 9/9，最终结果见上。
- [配置日志](../../build_qa/map-wad-1221/config.log) · [初次构建](../../build_qa/map-wad-1221/build.log) · [最终构建](../../build_qa/map-wad-1221/focused-build.log) · [核心构建](../../build_qa/map-wad-1221/unit-build.log)。最终构建保留先前已有的 `editor_window.cpp` 局部变量 `issues` 遮蔽成员警告。测试版 SHA-256 为 `B2D2B53A34F0EF97CF8B6D07357B64D49634DC03EA84FD1BC39F277993C01427`。

## 复现

在项目根目录的 PowerShell 中运行，首次配置前使用未占用的独立工作区。仅在此目录编译。

```powershell
$b='build_qa/map-wad-1221'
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
cmake --build $b -j 8 --target gams gams_ui_tests gams_tests
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorMaterials.MapWad*:EditorMaterials.RemoveImportedTexture*:EditorMaterials.BrowserConvertsImageToSelectedWadWithoutCreatingBrushes:EditorMaterials.ImageImportChecksTypeAndRoundTripsWaterAndBlueKey:MapEditor.ImportsPngJpegAndBmpIntoAnUntitledDraft:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
& "$b/gams_tests.exe" '--gtest_filter=Wad.ImagePack*:MapCopy.ImagePack*:MapCopy.RecoveryKeepsOwnCopiesAndBackupPreservesOriginal:MapCopy.NoEditAndLocalEditRoundTripAreByteExact:MapCopy.VerificationFailureLeavesHistoryAndLastSavedMarkerIntactForRetry'
Get-ChildItem $b -Recurse -File -Filter '*opengl*' | Measure-Object
```

## 边界和未验证项

包内标记加 SHA-256 用于辨别 GAMS 图片包格式和文件变化，无法证明作者身份或还原哪些编译器曾加载文件。所有同名文件均保留。旧版独立图片 WAD 沿用原路径，未自动迁移。自动恢复仅为新式自定义包保留独立副本。外部资源仍依赖其源文件。普通关闭后临时目录随最后一份草稿快照释放。强制终止进程、断电、跨卷故障、移动操作刚结束时的异步重名对话框、真实编译器及游戏读取均未实测。未运行全量回归，未动真实地图，未打包发布。无性能估算。

## 清理

[本轮可重建文件清单](../../build_qa/map-wad-1221/rebuildable.csv) 按目录范围、路径、大小、修改时间和重解析点核验。保留测试版、运行依赖、测试源码、日志与报告。

已清理 491 个本轮生成的中间文件、测试执行文件和临时缓存，按文件长度实测合计 641,212,088 字节（611.51 MiB），清单残留 0。测试版摘要保持不变。报告 15 个链接均可读取，`git diff --check` 通过，没有新增暂存项。
