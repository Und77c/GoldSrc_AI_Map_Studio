# BSP 只读浏览页 · 2026-12-23

参考用户图 2 和 [bspguy](https://github.com/wootguy/bspguy) 的界面，BSP 标签中的 3D 视图横向铺满浏览区。实体报告默认在左上角。拖动标题可移动，点三角形折叠，点 × 关闭。可用工具栏或「窗口」菜单重新显示。F11 临时隐藏面板及工具栏，退出时恢复原显示状态。

![合成房间的实体报告](bsp-browser.png)

[属性和引用](bsp-browser-properties.png) · [150% 缩放](../../build_qa/bsp-browser/final150/report.png) · [显示选项](../../build_qa/bsp-browser/final100/display.png) · [全屏](../../build_qa/bsp-browser/final100/fullscreen.png)

## 实测

沿用 `3c8c9b9` 的已有工作区，保留原有改动。Windows x64、MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、CMake Ninja Release、GoogleTest 1.15.2。使用临时设置、合成实体和 BSP、仓库固定房间样例及测试 WAD。测试版 [gams.exe（已清理）](refine-1224.md#archive-bsp-browser) 的 SHA256 为 `85B045F724DEDA533CE1679F17485D09C20014A0FC035B631ED52F43D3D6CDC6`。

- [首轮](../../build_qa/bsp-browser/initial/tests.log) 9 项通过、1 项未通过。名称距离框移入菜单后，原测试仍要求关闭菜单时可见。改为先展开菜单，再保留可见性、距离更新和持久化检查。截图发现亮色地图影响面板对比度，补绘深色底板。[复测](../../build_qa/bsp-browser/review/tests.log) 10 项通过。随后调整距离框高度和未勾选框的显示，并补充引用跳转及清除筛选断言。
- 100% 缩放，原生窗口 10 项全部通过，用时 8.488 秒。见[日志](../../build_qa/bsp-browser/final100/tests.log)及 [XML](../../build_qa/bsp-browser/final100/tests.xml)。
- 150% 缩放，同一组 10 项全部通过，用时 8.343 秒。见[日志](../../build_qa/bsp-browser/final150/tests.log)及 [XML](../../build_qa/bsp-browser/final150/tests.xml)。
- 另有 5 项 BSP 复制、粘贴与撤销测试在隔离剪贴板下全部通过，用时 0.672 秒。见[日志](../../build_qa/bsp-browser/clipboard/tests.log)及 [XML](../../build_qa/bsp-browser/clipboard/tests.xml)。Qt offscreen 平台提示无法创建 Vulkan 实例，这 5 项仅验证数据操作，渲染验证使用上面两组 Windows 原生窗口。

验证了 Vulkan 帧、F5 飞行、F11 切换、FPS、地图标签、实体双击定位、名称距离、触发区域、模型与纹理资源加载。检查了筛选计数、重复键、同一属性配对、精确与部分匹配、排除匹配、清除筛选、属性引用跳转和窗口缩小后报告的位置。旧版退出全屏时为右栏留出宽度的断言随新布局更新为检查视图占满宽度。

## 复现

保留[配置日志](../../build_qa/bsp-browser/config.log)、[初始构建](../../build_qa/bsp-browser/build.log)、[界面构建](../../build_qa/bsp-browser/updated.log)、[复测构建](../../build_qa/bsp-browser/review.log)和[最终构建](../../build_qa/bsp-browser/verify.log)。在仓库根目录新建 QA 工作区复现。

```powershell
$b='build_qa/bsp-browser-repro'
if (Test-Path -LiteralPath $b){ throw $b }
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
& 'F:\VSBuildTools2022\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG='1033'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON *> "$b/config.log"; if ($LASTEXITCODE) { Get-Content "$b/config.log" -Tail 8; exit 1 }
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0 *> "$b/build.log"; Get-Content "$b/build.log" -Tail 10
$native = 'BspWorkspace.OverlayReport*:BspWorkspace.VulkanNamedLabels*:BspWorkspace.VulkanSingleView*:BspWorkspace.VulkanFrameRate*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanGameCompiler*:BspWorkspace.VulkanLabelDistance*:BspWorkspace.MultipleBspTabs*:BspTransfer.BrowserLoadsWad*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks'
$copy = 'BspWorkspace.OpenActionAddsReadOnlyTab*:BspWorkspace.LocateBrushCopy*:BspWorkspace.CopyFiveFace*:BspWorkspace.CopyZeroFace*:BspTransfer.OpenSearchCopy*'
foreach ($run in @('final100','final150','clipboard')) {
    $out = "$b/$run"
    $env:QT_QPA_PLATFORM = if ($run -eq 'clipboard') { 'offscreen' } else { 'windows' }
    $env:QT_SCALE_FACTOR = if ($run -eq 'final150') { '1.5' } else { '1' }
    $filter = if ($run -eq 'clipboard') { $copy } else { $native }
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $env:GAMS_LAYOUT_SCREENSHOTS = "$pwd/$out"
    $env:GAMS_BSP_LAYOUT_SCREENSHOT = "$pwd/$out/browser.png"
    & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$out/tests.xml" *> "$out/tests.log"
}
```

## 范围和清理

只调整工作区内的 BSP 浏览标签，保留独立对话框的原布局。未试用真实地图、游戏或其他语言的界面。截图的 FPS 只代表当时的采样，未估算性能收益。未执行全量回归或打包。

保留可执行文件、运行依赖、测试日志、XML 和引用的截图，按[清理清单](../../build_qa/bsp-browser/cleanup.csv)核对可重建的编译中间文件、缓存和多余抓图。

清理前后测试目录分别为 724,408,130 和 101,594,818 字节，按文件长度实测移除 480 个文件，共 622,813,312 字节（593.96 MiB）。复核报告的 20 个本地链接、测试版哈希及 Git 状态和空白差异。
