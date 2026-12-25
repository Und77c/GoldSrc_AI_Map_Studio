# 特殊粘贴实时预览 · 2026-12-23

![16 份，每次沿 X 轴偏移 16 并绕 X 轴旋转 5°](../../build_qa/paste-preview-1223/native/preview.png)

## 实测

基线为 `3c8c9b9` 加已有工作区改动，保留上一轮标题栏修复。Windows 10 x64 19045、MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、GoogleTest 1.15.2、CMake Ninja Release。使用隔离 INI、合成几何和测试样例。[测试版 gams.exe（已清理）](refine-1224.md#archive-paste-preview-1223) 的 SHA256 为 `35EA58ED16332FAE04FD973A8CBDBAC67DEE9E2D0914EF5535B702C7CA27B346`。

| 平台与 Qt 缩放 | 专项结果 | 证据 |
| --- | --- | --- |
| Windows 100% | 1 项通过，1.659 秒 | [日志](../../build_qa/paste-preview-1223/native/tests.log) · [XML](../../build_qa/paste-preview-1223/native/tests.xml) · [Vulkan 视口](../../build_qa/paste-preview-1223/native/preview.png.camera.png) · [按 Esc 后](../../build_qa/paste-preview-1223/native/preview.png.cancel.png) |
| Windows 150% | 1 项通过，1.605 秒 | [日志](../../build_qa/paste-preview-1223/native150/tests.log) · [XML](../../build_qa/paste-preview-1223/native150/tests.xml) · [深色界面](../../build_qa/paste-preview-1223/native150/preview.png) |
| offscreen 100% | 11 项通过，0.712 秒 | [日志](../../build_qa/paste-preview-1223/final100/tests.log) · [XML](../../build_qa/paste-preview-1223/final100/tests.xml) · [三份副本](../../build_qa/paste-preview-1223/final100/preview.png) · [顶视图](../../build_qa/paste-preview-1223/final100/preview.png.grid.png) |
| offscreen 150% | 11 项通过，0.713 秒 | [日志](../../build_qa/paste-preview-1223/final150/tests.log) · [XML](../../build_qa/paste-preview-1223/final150/tests.xml) · [十六份副本](../../build_qa/paste-preview-1223/final150/preview.png.16.png) |

- Windows 用进程内的合成 MAP 片段调用特殊粘贴，未覆盖系统剪贴板。检查窗口的 `vulkanPresented`，在 3 份副本时从屏幕读取黄色轮廓像素，按 Esc 后再次取样为零。合成方块未加载材质，黑紫方格为缺失贴图的占位图案。
- 隔离剪贴板测试从右键菜单打开，修改数量、偏移和角度，切换四个投影并拖动预览。确认取消前后地图字节不变，越界提交失败后可以更正，成功后只增加一条历史，撤销恢复原文。还检查了剪切、点实体朝向、BSP 片段、实体链和多语言资源。offscreen 不支持 Vulkan，其平台提示可在日志中看到。
- 对照 16 份实际粘贴后的固体顶点，逐条核对预览边端点，容差为 0.01 地图单位。8 个固体 × 1024 份的预览使用每份 12 条外框边。这个大样例只检查预览。
- [初测](../../build_qa/paste-preview-1223/initial/tests.log)中一个新增测试在撤销后使用旧场景来读取固体，触发版本校验。改为读取撤销后的当前文档。指定本机字体目录解决离屏截图缺字。[修正后 100%](../../build_qa/paste-preview-1223/check100/tests.log) · [修正后 150%](../../build_qa/paste-preview-1223/check150/tests.log)。

## 复现

在仓库根目录运行。原生截图测试需要可见的 Windows 桌面和 Vulkan，测试时保持三维视口无遮挡。

```powershell
$b='build_qa/paste-preview-repro'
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
foreach ($platform in @('offscreen','windows')) {
    $env:QT_QPA_PLATFORM=$platform
    $filter='SpecialPaste.*:BspTransfer.OpenSearchCopyAndBothPasteCommandsPreserveDraftAndSource:MapEntityChain.RightClickPointCopiesBothDirectionsAndPastesIndependentChains:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks-SpecialPaste.NativeVulkanPreviewClearsOnEscape'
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

[配置日志](../../build_qa/paste-preview-1223/config.log) · [首次构建](../../build_qa/paste-preview-1223/build.log) · [预览构建](../../build_qa/paste-preview-1223/preview-build.log) · [复测构建](../../build_qa/paste-preview-1223/check-build.log) · [最终构建](../../build_qa/paste-preview-1223/native-build.log)

## 范围

线框展示位置和形状，不预判贴图、光照、实体逻辑或全部提交错误。最终检查仍在点击粘贴时进行。未测真实地图、x86、多显示器和性能，没有估算性能收益。未执行全量回归、游戏、打包或发布。

## 清理

[本轮编译中间文件清单](../../build_qa/paste-preview-1223/cleanup.csv)由 Ninja 目标预览和逐项路径核对生成。

用 Ninja 清理已确认的构建目标，清理前后实测移除 317 个中间文件，合计 623,731,039 字节（594.84 MiB）。主程序、两个辅助程序的哈希核对一致。保留专项测试程序、运行依赖、截图与日志，QA 目录另留约 5 MiB 的构建配置和 .NET 缓存供复现时使用。
