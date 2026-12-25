# 沿笔画续建失败提示 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-stroke-reason-1221) · [顶视图截图](../../build_qa/stroke-reason-1221/stroke-direction.png) · [构建和测试记录](../../build_qa/stroke-reason-1221/)

## 实测

以 56a1d5b 和[已有工作区](../../build_qa/stroke-reason-1221/baseline.txt)为起点，保留 85 项未暂存修改、69 项未跟踪文件，无暂存项。使用 MSVC 2022、Qt 6 Widgets、Ninja、Release x64 和合成方块、山体。

[修改前](../../build_qa/stroke-reason-1221/before.log)，新增四项测试均未通过。松手时若没有有效网格，原有文字只出现在底部。Enter 和右键会在检查空网格时直接返回。第一段向内与起点偏离共用起笔说明，单击没有形成线段时仍提示先选固体。草稿变更后确认也没有在顶视图提示。

[修改后 16 项通过](../../build_qa/stroke-reason-1221/after.log)。其中包括上述四项、后台预览期间改变草稿、取消过期任务、撤销和重做、修正方向后生成以及整段撤销。测试检查了可见提示文字、顶视图提示底色和草稿字节。[两倍缩放 5 项通过](../../build_qa/stroke-reason-1221/scaled.log)。人工查看普通和[两倍缩放](../../build_qa/stroke-reason-1221/scaled/stroke-direction.png)截图，第一段向内时顶视图下方能完整显示移动第二个点的建议。[山体预览](../../build_qa/stroke-reason-1221/selected-mountain-path.png) · [调整弯角](../../build_qa/stroke-reason-1221/extension-bend.png)。

[旧 OpenGL 设置专项](../../build_qa/stroke-reason-1221/vulkan.log)通过，切图前后及 F5 都使用 Vulkan。测试目录未发现 OpenGL DLL。四份语言 JSON 均可解析。

## 复现命令

从项目根目录运行。使用新的独立构建目录可直接验证最终代码。[配置](../../build_qa/stroke-reason-1221/configure.log)、[初次编译](../../build_qa/stroke-reason-1221/build.log)、[修改后编译](../../build_qa/stroke-reason-1221/after-build.log)。本机 Ninja 未正确识别中文包含文件前缀，增量编译前按日志把[引用 map_editor.h 的目标文件](../../build_qa/stroke-reason-1221/header-objects.txt)时间设为 2000 年，强制重新编译这些对象。

```powershell
$b='build_qa/stroke-reason-1221'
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
cmake --build $b -j 10 --target gams gams_ui_tests
# 仅在原版加上四项测试时运行
& "$b/gams_ui_tests.exe" '--gtest_filter=StrokeExtensionPreview.WrongDirection*:StrokeExtensionPreview.ShortStroke*:StrokeExtensionPreview.ClosedPath*:StrokeExtensionPreview.ChangedDraft*'
# 最终版
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_LAYOUT_SCREENSHOTS="$pwd/$b"
& "$b/gams_ui_tests.exe" '--gtest_filter=StrokeExtensionPreview.*:MapEditor.StrokeExtensionReportsDraftChangeDuringValidation:MapEditor.StrokeExtensionOnlyCommitsLatestCheckedRelease:MapEditor.StrokeExtensionDragMatchesFinalBoundsAndRejectsFoldbacks:MapEditor.StrokeExtensionDrawsFromSelectionPreviewsCancelsAndCommits:MapEditor.AssistantStrokeChecksAndReversesPreviewOnlyForSelectedOwner'
$env:QT_SCALE_FACTOR='2'
$env:GAMS_LAYOUT_SCREENSHOTS="$pwd/$b/scaled"
New-Item -ItemType Directory -Force "$b/scaled"
& "$b/gams_ui_tests.exe" '--gtest_filter=StrokeExtensionPreview.WrongDirection*:StrokeExtensionPreview.ShortStroke*:StrokeExtensionPreview.ClosedPath*:StrokeExtensionPreview.ChangedDraft*:MapEditor.StrokeExtensionReportsDraftChangeDuringValidation' *> "$b/scaled.log"
Remove-Item Env:QT_SCALE_FACTOR
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice' *> "$b/vulkan.log"
```

## 范围

没有性能估算。未使用真实地图，未核实用户遇到的具体路径。未逐项触发所有 MAP 容量、读取和写入错误，未测试 x86 或所有语言的界面。未做全量回归、打包或发布。

## 清理

本轮仅清理[清单](../../build_qa/stroke-reason-1221/rebuildable.csv)中可重建的中间文件。保留测试版、依赖、日志、截图和测试源码。

逐个核对路径、链接属性、长度和修改时间后删除 456 个文件，按文件长度实测共 595,254,456 字节（567.68 MiB），清单残留 0 项。[测试版 SHA-256](../../build_qa/stroke-reason-1221/hash.txt) 清理前后一致。[最终状态](../../build_qa/stroke-reason-1221/final-status.txt)相比基线新增 stroke_extension.cpp 的修改和本报告，其他编辑位于已有修改的文件中。无暂存项，`git diff --check` 通过。
