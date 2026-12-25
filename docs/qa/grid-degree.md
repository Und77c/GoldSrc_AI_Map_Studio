# 2D 旋转与整数输入 · 2026-12-23

Windows 10 x64，Qt 6.8.1，MSVC 2022，CMake Ninja Release。使用工作区已有改动及隔离设置、合成方块。构建目标为 `gams` 和 `gams_ui_tests`。

## 排查记录

旧实现下运行 `gams_ui_tests --gtest_filter=MapEditor.GridCornerDragRoundsToOneDegreeInEachPlane:SpecialPaste.ContextMenuDialogCancelRetryAndUndo`，两项均失败。[日志](../../build_qa/grid-degree-1223/before/tests.log)显示 1.2° 的拖动没有提交，特殊粘贴仍保留三位小数。改动后首次[离屏 5 项通过](../../build_qa/grid-degree-1223/after/tests.log)。[首次 Windows 测试](../../build_qa/grid-degree-1223/native/tests.log)中两个旋转测试通过，`SpecialPaste.NativeVulkanPreviewClearsOnEscape` 使用的屏幕区域被其他窗口遮挡，未测得轮廓。两张无关的桌面抓图不作为测试证据。改为直接读取视口控件，保留轮廓像素和 Vulkan 直接呈现状态的检查。

## 最终实测

基线为 `3c8c9b9` 及已有工作区改动，保留此前的标题栏和特殊粘贴预览。C++20、GoogleTest 1.15.2、Windows 10 19045 x64。[测试版（已清理）](refine-1224.md#archive-grid-degree-1223) 的 SHA256 为 `F9D6A5AC6C8F13F454A810FD09E85A2ACCDCDAD683013005DED044DA35404850`。

| 平台与 Qt 缩放 | 结果 | 证据 |
| --- | --- | --- |
| Windows 100% | 3 项通过，4.056 秒 | [日志](../../build_qa/grid-degree-1223/direct100/tests.log) · [XML](../../build_qa/grid-degree-1223/direct100/tests.xml) · [特殊粘贴整数输入](../../build_qa/grid-degree-1223/direct100/preview.png) |
| Windows 150% | 3 项通过，4.041 秒 | [日志](../../build_qa/grid-degree-1223/direct150/tests.log) · [XML](../../build_qa/grid-degree-1223/direct150/tests.xml) · [旋转预览](../../build_qa/grid-degree-1223/direct150/topView-drag.png) · [尺寸](../../build_qa/grid-degree-1223/direct150/frontView-result.png) |
| offscreen 100% | 5 项通过，1.066 秒 | [日志](../../build_qa/grid-degree-1223/final100/tests.log) · [XML](../../build_qa/grid-degree-1223/final100/tests.xml) |
| offscreen 150% | 5 项通过，1.166 秒 | [日志](../../build_qa/grid-degree-1223/final150/tests.log) · [XML](../../build_qa/grid-degree-1223/final150/tests.xml) |

- XY 拖动 1.2° 得到 [1°](../../build_qa/grid-degree-1223/direct100/topView-drag.png)，XZ 拖动 −1.3° 得到 [−1°](../../build_qa/grid-degree-1223/direct100/frontView-drag.png)，YZ 拖动 59.8° 得到 [60°](../../build_qa/grid-degree-1223/direct100/sideView-drag.png)。核对实际顶点，误差小于 0.01 地图单位。0.4° 不提交，撤销后原始字节相同。3D 步长设置为 15° 时这三组结果仍成立。
- 人工检查[旋转后选框](../../build_qa/grid-degree-1223/direct100/topView-result.png)，原来 96 × 64 的合成方块转 1° 后标为 X 97、Y 66，左上标注为 (−49, −33)。取整只在显示时进行。旧手柄测试需要转到直角才能继续检查倾斜，已改用实际 90° 拖动，保留后续断言和快速旋转命令的验证。
- 六个特殊粘贴输入框均无小数位。旧值 −4.6 和 10.4 打开后显示 −5 和 10，按 Esc 后旧偏好不变。22.5° 经输入框变为 23°，确认后重新打开为 23°。同时检查粘贴预览、越界重试、撤销和翻译资源。
- Windows 上验证 Vulkan 直接呈现状态，检查[视口轮廓](../../build_qa/grid-degree-1223/direct100/preview.png.camera.png)和[取消后画面](../../build_qa/grid-degree-1223/direct100/preview.png.cancel.png)。黑紫格为无材质合成样例。离屏平台的 Vulkan 初始化提示不计作原生验证。误截的两张图片均已删除，保留该次失败的文字日志。

## 复现

```powershell
$b='build_qa/grid-degree-repro'
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='offscreen'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:VSLANG='1033'
$env:QT_QPA_FONTDIR="$env:WINDIR\Fonts"
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
& 'F:\VSBuildTools2022\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG='1033'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams gams_ui_tests -- -k 0
foreach ($platform in @('windows','offscreen')) {
    $env:QT_QPA_PLATFORM=$platform
    $filter='MapEditor.GridCornerDragRoundsToOneDegreeInEachPlane:MapEditor.RepeatedGridClicksCycleHandlesAndTransformInEachPlane:SpecialPaste.ContextMenuDialogCancelRetryAndUndo:SpecialPaste.PreviewMatchesCommittedSeriesWithoutWritingTheDraft:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks'
    if ($platform -eq 'windows') { $filter='MapEditor.GridCornerDragRoundsToOneDegreeInEachPlane:MapEditor.RepeatedGridClicksCycleHandlesAndTransformInEachPlane:SpecialPaste.NativeVulkanPreviewClearsOnEscape' }
    foreach ($scale in @(1,1.5)) {
        $env:QT_SCALE_FACTOR=[string]$scale
        $out="$b/$platform-$scale"
        New-Item -ItemType Directory -Path $out -Force | Out-Null
        $env:GAMS_GRID_DEGREE_SHOTS="$pwd/$out"
        $env:GAMS_SPECIAL_PASTE_SCREENSHOT="$pwd/$out/preview.png"
        & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$out/tests.xml" *> "$out/tests.log"
    }
}
```

[配置](../../build_qa/grid-degree-1223/config.log) · [初始构建](../../build_qa/grid-degree-1223/build.log) · [角度与标注构建](../../build_qa/grid-degree-1223/degree-build.log) · [视口截图测试构建](../../build_qa/grid-degree-1223/viewport-build.log)

## 未验证范围

未使用真实地图，未验证 x86、其他显示器或 Windows 系统 DPI 切换。没有性能估算，未运行全量回归、游戏或打包发布。

## 清理

按 Ninja 预览生成[本轮编译中间文件清单](../../build_qa/grid-degree-1223/cleanup.csv)。

核对路径后移除 317 个编译中间文件、147 个[配置和缓存文件](../../build_qa/grid-degree-1223/build-cache.csv)及 2 张误截图片，文件长度合计 626,832,585 字节，约 597.8 MiB。保留测试程序、依赖、截图和日志。测试版哈希核对一致。删除缓存时有 11 个 DLL 被拒绝访问，核实仍由 VBCSCompiler 加载。暂留在 `build_qa/grid-degree-1223/tmp/VBCSCompiler`，共 2,242,352 字节。未中断该编译服务。
