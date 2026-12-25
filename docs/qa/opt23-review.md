# 资源、构建历史与切换地图回归

2026-12-20，基线 `56a1d5bc7aa667ddca336ad171d9879cbae60e49`。开始时在 main 分支，暂存、未暂存和未跟踪项均为空。使用 Windows x64、MSVC 2022、Qt 6.8.1、Ninja Release、GoogleTest 1.15.2、RTX 5070。主程序在 [本轮测试目录](../../build_qa/opt23-review/) 中，未打包和发布。

## 结论

本轮指定的不同测试共 400 项，396 项通过，4 项因未配置外部编译器而跳过。另有 6 项默认停用的用例未计入。主程序 `--smoke-test` 返回 0。仅使用固定样例、合成数据和模拟编译器。没有运行游戏或 HLDS。

| 触发与旧版结果 | 改动和验收 |
|---|---|
| `Builder::map` 把 UTF-8 的水声.wav 和信标.spr 按 Latin-1 读取，两个引用未解析。`soundRef` 将截断的 WAV 标为已找到 | 资源索引和预检共用路径解码和 WAV 结构检查。两个中文路径解析成功，截断 WAV 为唯一无效引用 |
| `AssetManager::refresh` 用浏览列表核对全部历史文件，六面天空和 HULL 不在列表里，完整快照报不符 | 对 TGA 和 HULL 另行核对哈希。完整快照正常打开，改动 HULL 后校验失败 |
| `Window::showHistory` 只读前 96 MiB JSON 和前 32 MiB 日志，合法报告显示零条，末尾诊断不可见 | x64 正确读取填充 96 MiB 空白的合法报告。损坏 JSON 和 257 MiB 文件均有明确提示。大日志显示尾部，能定位首行与第 32770 行，导出与原文件 SHA-256 相同 |
| `Window::applyReport` 一次生成 4097 个诊断行控件 | 8193 条交错信息与警告只创建首批 512 条，末页仍可定位到第 8193 行。切换报告后页码复位 |

先补用例，再运行旧实现。[资源基线](../../build_qa/opt23-review/red-core.log) 中首次日志用例使用了未重新链接的模拟器，重建后 5 次均通过，见 [计时基线](../../build_qa/opt23-review/before-time.log)。[历史窗口基线](../../build_qa/opt23-review/red-ui.log) 记录快照误报和截断。首次修复后定位选区多含段落分隔符，改为只选当前行文本，已复测。

## 实测耗时

使用相同构建参数、合成内容和操作。单位为毫秒。P95 按从小到大排序取向上取整的第 95 百分位，小样本下等于最大值。表中为每版样本数。

| 场景 | 样本 | 原中位数 | 新中位数 | 原 P95 | 新 P95 |
|---|---:|---:|---:|---:|---:|
| 当前地图索引，目录里另有 64 MiB 未引用文件 | 5 | 358.320 | 0.364 | 364.490 | 0.380 |
| 64 MiB WAD 冻结和校验 | 5 | 145.342 | 106.728 | 146.248 | 107.460 |
| 同一 WAD 生成工作副本 | 5 | 103.715 | 104.466 | 104.493 | 108.239 |
| 模拟 CSG 构建，含 30000 行进度和末行警告 | 5 | 286 | 214 | 298 | 229 |
| 打开 8193 条历史报告并构建首屏诊断 | 5 | 90.682 | 34.060 | 107.824 | 92.933 |
| Vulkan 释放 2048 张纹理的场景 | 9 | 11.738 | 3.466 | 12.631 | 3.872 |
| Vulkan 移动帧间隔 | 383 | 9.114 | 9.281 | 11.193 | 11.501 |
| 同一路线点选 | 32 | 1.857 | 1.851 | 2.605 | 2.347 |

索引只统计首次扫描，读取未引用文件的成本转移到打开时。WAD 仅对复制后的两次独立校验并行调度，保留所有哈希检查。工作副本准备未见改善。模拟构建时间包括探测和启动进程，不能外推真实编译器提速。诊断计时包括读取报告、生成列表和打开窗口。

Vulkan 以 1920×1080 离屏渲染 8192 个动画模型和 32768 个精灵。每版同一路线两圈共 384 帧，剔除首帧没有前帧的间隔，保留点选和画面采样开销。12 对图像哈希及 32 次点选结果全部相同。帧间隔中位数和 P95 略升，未证实连续移动提速。另在新版运行 10 圈共 1920 帧，10 个圈末采样的设备堆用量均为 368685056 字节，纹理缓存均为 100958208 字节。不能据此排除更长会话的内存增长。

## 测试记录与复现

[核心 216 通过、4 跳过](../../build_qa/opt23-review/core.log) · [界面和 F5 共 166 通过](../../build_qa/opt23-review/ui.log) · [BSP 浏览 13 通过](../../build_qa/opt23-review/bsp.log) · [十圈动画测试通过](../../build_qa/opt23-review/endurance.log) · [主程序启动](../../build_qa/opt23-review/smoke.log)

在 VS 2022 x64 开发环境中从项目根目录运行。合成动画使用本机既有的 24 个 MDL 和 48 个 SPR，来源见[动画测试记录](dynamic-crowd.md)。对照测试使用相同测试代码，分别在相关模块修改前后构建。编译输出和临时目录均限定在本轮工作区。

```powershell
$b = "build_qa/opt23-review"
$env:TEMP = "$PWD/$b/tmp"
$env:TMP = $env:TEMP
$env:Path = "$PWD/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_FORCE_STDERR_LOGGING = "1"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include"
cmake --build $b -j 6 --target gams_tests gams_ui_tests gams
$env:GAMS_STRESS_DISCARD = "1"
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_CYCLES = "2"
& "$b/gams_tests.exe" "--gtest_filter=DesktopDependency.*:Adapter.*:Bsp.*:Project.*:MapInfo.*:Qa.*:P15.*:EntityQA.*:MapDocument.*:Fgd.*:EntityIndex.*:CompilerBuild.*:MapDiagnostics.*:SnapshotBuild.*:Wad.*:Sprite.*:AssetIndex.*:Wave.*:SkyBox.*:PlayerClearance.*"
& "$b/gams_ui_tests.exe" "--gtest_filter=Desktop.History*:Desktop.LargeDiagnostics*:Desktop.ReportPages*:Desktop.OpensArchived*:Desktop.ProjectProbe*:Desktop.EntityWarning*:Desktop.BreakCancels*:Desktop.KeyboardF9*:Desktop.JackShortcuts*:Desktop.RunMapUsesConfigured*:SnapshotDesktop.*:AssetBrowser.*:ResourceBrowser.*:SoundBrowser.*:VulkanLifetime.*:WalkEntities.*:EditorLayoutTest.WindowMessages*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.*DoorChoices*:EditorLayoutTest.EmptyHostage*:EditorLayoutTest.ObjectPropertiesShowsCompactOrigin*:EditorLayoutTest.ChineseWallSwitches*:PointPicking.*:VulkanToolTransparency.*:VulkanFaceSelection.*:ViewPerformance.VulkanStaticMaterial*:ViewPerformance.VulkanSprite*:ViewPerformance.VulkanAnimatedCrowd"
& "$b/gams_ui_tests.exe" "--gtest_filter=BspWorkspace.Vulkan*:BspTransfer.Vulkan*"
& "$b/gams.exe" --smoke-test
& "$b/gams_tests.exe" "--gtest_filter=AssetIndex.LiveMap*:CompilerBuild.LargeProgress*" --gtest_repeat=5
& "$b/gams_ui_tests.exe" "--gtest_filter=VulkanLifetime.DiscardMany*" --gtest_repeat=3
& "$b/gams_ui_tests.exe" "--gtest_filter=ViewPerformance.VulkanAnimatedEndurance"
& "$b/gams_ui_tests.exe" "--gtest_filter=Desktop.LargeDiagnostics*" --gtest_repeat=5
$env:GAMS_STRESS_WAD = "1"
& "$b/gams_tests.exe" "--gtest_filter=SnapshotBuild.LargeWad*" --gtest_repeat=5
$env:GAMS_ENDURANCE_CYCLES = "10"
& "$b/gams_ui_tests.exe" "--gtest_filter=ViewPerformance.VulkanAnimatedEndurance"
```

原始对照数据保留在本轮目录的 `before-*.log`、`after-*.log`，分别按 time、wad、diag、discard、motion 分类。回归另存 core.xml、ui.xml、bsp.xml。首次全量构建使用 10 个并行任务，增量构建使用 6 个。旧 OpenGL 设置下 MAP 和 F5 实测为 Vulkan，BSP 的 Vulkan 浏览用例通过。测试目录未发现 OpenGL 模块。

## 未验证与限制

4 个跳过项涉及 SDHLT 的刷体限制、光照样式以及 VHLT 的续编外部纹理和 WAD 优先级。未测真实地图、第三方编译器、x86、其他驱动和发布包。x86 报告读取上限仍为 96 MiB，x64 为 256 MiB，超过上限需另行查看原始归档。合成大 JSON 使用空白填充测读取边界，未测数百万条诊断或长时间真实编辑。未估算真实项目的提速。

## 清理与交付

按[本轮生成文件清单](../../build_qa/opt23-review/rebuildable.csv)核对路径和占用状态，清理 419 个文件，包括编译对象、静态库、中间资源、构建缓存和冗余编译输出。逐项复核已移除，按文件长度合计 588497389 字节（561.23 MiB），未测磁盘分配单元变化。保留本轮日志、测量数据、测试程序和运行依赖。清理后去除开发用 Qt 路径，等待主程序完成 [启动自检](../../build_qa/opt23-review/smoke-clean.log)，退出码为 0。

测试程序位于 [gams.exe（已清理）](refine-1224.md#archive-opt23-review)，SHA-256 为 `A6F26FD93BFADF94AD20ACDD329D46C40E5FB1737EAA9E127D2DD092B0958B0B`。
