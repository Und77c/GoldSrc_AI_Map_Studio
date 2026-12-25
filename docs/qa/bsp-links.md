# BSP 实体目标连线和直接移动 · 2026-12-23

点选中间的 relay 后，蓝色箭头来自 button，金色箭头指向 lamp，绿色双箭头连接 reset。下方的 unused 和 extra 没有直接连到所选实体。按住 Ctrl 可多选。点世界或无关联实体清除连线。「显示选项」里的「显示实体目标连线」默认开启，可独立关闭。

![合成 BSP 选中 relay 的实测画面](bsp-links.png)

[150% 缩放截图](../../build_qa/bsp-links/final150/links.png) · [测试版 gams.exe（已清理）](refine-1224.md#archive-bsp-links)

参考 [bspguy 的选区与方向判定](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/src/editor/Editor_draw.cpp#L1551-L1660)和[实体目标解析](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/src/bsp/Entity.cpp)。沿用 GAMS 的 MAP 目标线颜色和箭头。BSP 按可定位的实体分组，处理 target、master、killtarget、LaserTarget、LightningStart、LightningEnd、FGD 标注的目标字段及 multi_manager 键名。跳过动态目标、自引用、没有坐标或模型的端点。每个选区上限 8192 条，按视图深度遮挡。

## 实测

沿用 `3c8c9b9` 工作区，保留已有改动。Windows x64、MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。使用隔离设置、合成实体、临时 BSP 及固定房间样例。测试版 SHA256 为 `1CFE16D658369B05BC63447C43BAD126AFD58AE9F8D362EED4C024570C9E1EE4`。

- [初测](../../build_qa/bsp-links/initial/tests.log) 12 项通过。查看截图后，按点实体方块或 FGD 边界调整箭头端点。
- 100% 缩放，Windows 原生窗口 12 项全部通过，7.248 秒。见[日志](../../build_qa/bsp-links/final100/tests.log)和 [XML](../../build_qa/bsp-links/final100/tests.xml)。
- 150% 缩放，相同 12 项全部通过，7.354 秒。见[日志](../../build_qa/bsp-links/final150/tests.log)和 [XML](../../build_qa/bsp-links/final150/tests.xml)。
- 另有 5 项 BSP 复制粘贴测试在隔离剪贴板下全部通过，0.692 秒。见[日志](../../build_qa/bsp-links/clipboard/tests.log)和 [XML](../../build_qa/bsp-links/clipboard/tests.xml)。Qt offscreen 不支持 Vulkan，这组只验证复制、粘贴、切换和撤销，渲染验证来自前两组原生窗口。

实际点击 3D 方块、触发器标签及切换报告选区，检查上游、下游、互相触发、重复延迟输出、无坐标目标、自引用和多选。关闭名称后验证三种颜色各超过 100 个像素，关闭连线后三种颜色的像素数都归零。检查隐藏触发区域时对应连线消失，重新显示后恢复。测试结束后核对 BSP 原始字节一致。

在视图中逐个按 W、A、S、D，检查进入自由浏览时位置连续，随后分别沿前、左、后、右移动。按住 W 后切换到搜索框，输入 wasd 并核实相机停止。另测 Ctrl 组合键、Esc、F5、出生点、升高、右键转向、标签切换和 F11。

## 复现

保留[配置](../../build_qa/bsp-links/config.log)、[构建](../../build_qa/bsp-links/build.log)、[初测构建](../../build_qa/bsp-links/updated.log)和[最终构建](../../build_qa/bsp-links/verify.log)日志。在项目根目录使用新的 QA 目录运行。

```powershell
$b='build_qa/bsp-links-repro'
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
$native = 'BspWorkspace.SelectedTargetArrows*:BspWorkspace.DirectWasd*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanSingleView*:BspWorkspace.VulkanNamedLabels*:BspWorkspace.OverlayReport*:BspWorkspace.VulkanFrameRate*:BspTransfer.VulkanFreeFlightStartsAtSpawn*:TargetLinkSelection.*:EditorLayoutTest.DenseTargetLinks*:EntityLink.ManagerPreservesMetadata*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks'
$copy = 'BspWorkspace.OpenActionAddsReadOnlyTab*:BspWorkspace.LocateBrushCopy*:BspWorkspace.CopyFiveFace*:BspWorkspace.CopyZeroFace*:BspTransfer.OpenSearchCopy*'
foreach ($run in @('final100','final150','clipboard')) {
    $out = "$b/$run"
    $env:QT_QPA_PLATFORM = if ($run -eq 'clipboard') { 'offscreen' } else { 'windows' }
    $env:QT_SCALE_FACTOR = if ($run -eq 'final150') { '1.5' } else { '1' }
    $filter = if ($run -eq 'clipboard') { $copy } else { $native }
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $env:GAMS_LAYOUT_SCREENSHOTS = "$pwd/$out"
    & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$out/tests.xml" *> "$out/tests.log"
}
```

## 范围与清理

未测试真实地图、所有模组的特有字段或游戏运行时目标。未估算帧率或性能收益，未运行全量回归或打包。保留测试版、依赖、测试日志、XML 和截图，按[清单](../../build_qa/bsp-links/cleanup.csv)核验本轮可重建的编译中间文件、缓存与重复截图。

清理前后测试目录分别为 722,301,943 和 100,998,603 字节。按文件长度实测移除 468 个文件，共 621,303,340 字节（592.52 MiB）。复核报告的 15 个本地链接、测试版哈希、Git 状态和空白差异。
