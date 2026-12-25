# 特殊粘贴偏移步长与一位小数 · 2026-12-23

## 实测

X、Y、Z 的偏移和旋转均保留一位小数，副本数量沿用整数。普通对象没有保存值时，X 初始偏移仍为一格。上下箭头每次加减 1 个地图单位，旋转步长仍为 1°。

- Windows 原生控件上，鼠标点上箭头，X 从 [16.0](../../build_qa/paste-step-1223/windows-1/preview.png) 变成 [17.0](../../build_qa/paste-step-1223/windows-1/preview.png.up.png)，再点下箭头回到 16.0。核对两张截图中副本间距和输入值的变化。Y 从 −4.6 加到 −3.6 并可减回原值。旧旋转值 10.4° 加载正确，Esc 不改写设置。检查 Vulkan 直接呈现状态、预览轮廓和取消后的清除。
- 在隔离剪贴板中将网格分别设为 16 和 64。三个轴的偏移框均把 16.24 取为 16.2，方向键上调至 17.2，下调回 16.2。确认后再次打开仍为 [22.5°](../../build_qa/paste-step-1223/offscreen-1.5/preview.png)，验证越界后重试、粘贴与撤销。
- Windows 在 100% 和 150% 缩放下各通过 1 项，分别用时 [1.503 秒](../../build_qa/paste-step-1223/windows-1/tests.log) 和 [1.575 秒](../../build_qa/paste-step-1223/windows-1.5/tests.log)。离屏模式各通过 3 项，分别用时 [0.380 秒](../../build_qa/paste-step-1223/offscreen-1/tests.log) 和 [0.398 秒](../../build_qa/paste-step-1223/offscreen-1.5/tests.log)。离屏平台不支持 Vulkan，仅据 Windows 原生用例验证 Vulkan。
- [测试版 gams.exe（已清理）](refine-1224.md#archive-paste-step-1223) 的 SHA256 为 `F2D3ED09DF1E116D44FE83BE46EA231554FF1A0098E2B895D35A7747A79782BC`。

## 复现

以提交 `3c8c9b9` 和已有工作区改动为基线，保留之前的预览、整数选框与 2D 拖动旋转。Windows 10 x64、C++20、MSVC 2022、Qt 6.8.1 Widgets、GoogleTest 1.15.2、CMake Ninja Release。使用独立的 QA 目录、临时 INI 和合成固体。仅在 QA 配置中将 UI 测试目标限定为测试入口和特殊粘贴文件。主程序使用项目原有的 gams 目标。

```powershell
$b='build_qa/paste-step-repro'
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='offscreen'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:VSLANG='1033'
$env:QT_QPA_FONTDIR="$env:WINDIR\Fonts"
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
@'
cmake_language(DEFER CALL set_property TARGET gams_ui_tests PROPERTY SOURCES
  tests/integration/desktop.cpp tests/integration/special_paste.cpp)
'@ | Set-Content -LiteralPath "$b/focus.cmake" -Encoding utf8
& 'F:\VSBuildTools2022\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG='1033'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON "-DCMAKE_PROJECT_GoldSrcAIMapStudio_INCLUDE=$pwd/$b/focus.cmake"
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($platform in @('windows','offscreen')) {
    $env:QT_QPA_PLATFORM=$platform
    $filter='SpecialPaste.ContextMenuDialogCancelRetryAndUndo:SpecialPaste.PreviewMatchesCommittedSeriesWithoutWritingTheDraft:SpecialPaste.CompoundStepsPreserveGroupPivotOwnerAndSingleHistoryEntry'
    if ($platform -eq 'windows') { $filter='SpecialPaste.NativeVulkanPreviewClearsOnEscape' }
    foreach ($scale in @(1,1.5)) {
        $env:QT_SCALE_FACTOR=[string]$scale
        $out="$b/$platform-$scale"
        New-Item -ItemType Directory -Path $out -Force | Out-Null
        $env:GAMS_SPECIAL_PASTE_SCREENSHOT="$pwd/$out/preview.png"
        & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$out/tests.xml" *> "$out/tests.log"
    }
}
```

[专项构建设置](../../build_qa/paste-step-1223/focus.cmake) · [配置日志](../../build_qa/paste-step-1223/config.log) · [首次构建](../../build_qa/paste-step-1223/build.log) · [最终构建](../../build_qa/paste-step-1223/final-build.log)

## 范围

没有改动地图的网格间距、2D 手柄步长或选框标注精度。未测试真实地图、x86 及系统 DPI 动态切换。无性能估算，未运行全量回归、游戏、打包或发布。

## 清理

[本轮编译中间文件清单](../../build_qa/paste-step-1223/cleanup.csv)由 Ninja 清理预览和路径核对生成。

移除 268 个中间文件及 147 个[配置与缓存文件](../../build_qa/paste-step-1223/build-cache.csv)，实测文件长度合计 455,109,294 字节，约 434 MiB。保留测试版、测试程序、运行依赖及报告证据。另有 11 个 DLL 共 2,242,352 字节仍由编译服务加载，暂留在 `build_qa/paste-step-1223/tmp/VBCSCompiler`。
