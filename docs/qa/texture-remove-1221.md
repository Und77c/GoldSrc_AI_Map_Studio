# 纹理浏览器移除自定义纹理 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-texture-remove-1221) · [未使用](../../build_qa/texture-remove-1221/browser-free.png) · [正在使用](../../build_qa/texture-remove-1221/browser-used.png) · [确认移除](../../build_qa/texture-remove-1221/browser-confirm.png) · [操作说明](../manual/materials.md#移除自定义纹理)

## 结果

在 Windows x64 上用 MSVC 2022、C++20、Qt 6 Widgets、GoogleTest 1.15.2 和 Release 配置实测。基线为 56a1d5b 和[已有 90 个修改、73 个未跟踪项](../../build_qa/texture-remove-1221/baseline.txt)。使用合成图片、临时 MAP 和仓库内固定测试样例。

[添加功能前](../../build_qa/texture-remove-1221/before.log)无法找到移除按钮。[首轮](../../build_qa/texture-remove-1221/feature.log)3 项通过，[扩展保护检查](../../build_qa/texture-remove-1221/protect.log)8 项通过，[最终纹理专项](../../build_qa/texture-remove-1221/surface.log)9/9 通过。各轮包含重复用例，未累加计数。

| 场景 | 实测结果 |
| --- | --- |
| 未使用的 MY_TILE | 默认选中取消，取消后草稿字节不变。确认后仅移除对应引用，KEEP 仍可用，PNG 和 WAD 保留。撤销后草稿字节和纹理恢复 |
| 固体使用小写 my_tile | 识别为同一纹理，显示正在使用并禁用按钮 |
| 普通纹理包或生成文件被外部改写 | 普通 WAD 的按钮禁用。导入后改写文件，再调用移除被拒绝，草稿不变 |
| 最后一个导入包和同名重加 | 移除后地图不再引用此 WAD。相同内容复用原路径，改变内容时另存，旧 WAD 摘要不变 |
| 表面特性的贴图预览 | 临时 MAP 使用相对路径。未提交的 BLUE 不可移除，移除 EXTRA 后 BLUE 预览仍保留 |
| 相关功能 | PNG、JPEG、BMP、透明及水纹理导入，大小写用量合并，纹理筛选、贴面和撤销用例通过 |
| [200% 缩放](../../build_qa/texture-remove-1221/scale.log) | 新增 3 项用例重复两轮，6/6 通过。[未使用](../../build_qa/texture-remove-1221/zoom-free.png) · [已使用](../../build_qa/texture-remove-1221/zoom-used.png) · [确认框](../../build_qa/texture-remove-1221/zoom-confirm.png) |
| [旧 OpenGL 配置](../../build_qa/texture-remove-1221/preview.log) | 1/1 通过。MAP、漫游和 BSP 继续使用 Vulkan。[目录检查](../../build_qa/texture-remove-1221/modules.log)未发现文件名含 OpenGL 的模块 |

英文、日文、韩文、俄文资源均可解析，分别包含本次 7 个提示。

## 行为与限制

[导入与保存](../../apps/desktop/editor_window.cpp)成功后，在当前用户设置中记录规范路径和 WAD 内容的摘要。[浏览器](../../apps/desktop/material_browser.cpp)核对来源、使用计数和待应用的预览。[移除逻辑](../../apps/desktop/imported_texture.cpp)重新检查文件、地图声明、固体面和实体 texture 属性。确认后仅修改当前草稿的 worldspawn.wad，保留其他包和磁盘文件。关闭浏览器后可按 Ctrl+Z 撤销。

旧版导入未留下本机记录，清除配置、移动或替换文件也会使校验失效。仅凭文件名不能移除。移除不会释放 WAD 占用的磁盘空间。未单独验证真实地图、跨电脑迁移、游戏内效果及所有语言布局。未作性能估算、全量回归、打包或发布。

## 复现

[测试源码](../../tests/integration/editor_materials.cpp) · [配置](../../build_qa/texture-remove-1221/config.log) · [初始构建](../../build_qa/texture-remove-1221/build.log) · [最终构建](../../build_qa/texture-remove-1221/surface-build.log)

在项目目录使用现有本地依赖。重跑请选独立空 QA 目录，以保留本轮结果。

```powershell
$b='build_qa/texture-remove-1221'
New-Item -ItemType Directory -Force "$b/tmp"
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_REMOVE_SHOT="$pwd/$b/browser"
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorMaterials.RemoveImportedTexture*:EditorMaterials.BrowserConvertsImageToSelectedWadWithoutCreatingBrushes:EditorMaterials.ImageImportChecksTypeAndRoundTripsWaterAndBlueKey:MapEditor.ImportsPngJpegAndBmpIntoAnUntitledDraft:EditorMaterials.FaceCountsMergeCaseVariantsAcrossReloadAndUndo:EditorMaterials.PickFilterCancelPaintOneFaceOrPaintTheWholeBrush:SurfaceProperties.UndoRedoRestoresTexturePreviewAndAppliedFaceWithFieldFocus'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
$env:QT_SCALE_FACTOR='2'
$env:GAMS_REMOVE_SHOT="$pwd/$b/zoom"
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorMaterials.RemoveImportedTexture*' --gtest_repeat=2
```

## 清理

按[本轮清单](../../build_qa/texture-remove-1221/rebuildable.csv)核对路径、链接属性、文件长度和修改时间，保留测试版、运行依赖、截图、日志和复现用例。

清理 458 个编译中间文件、测试程序和缓存。按文件实际长度合计 598,204,127 字节（570.49 MiB），清单残留 0。清理前后测试版 SHA-256 均为 69685971D970144B953923B7F946AA9F3E621310A236F5B18A8ACB88CC5662CF。已核对[最终状态](../../build_qa/texture-remove-1221/final-status.txt)，无暂存改动，`git diff --check` 通过。
