# 编译消息、历史资源和大报告回归

2026-12-20，main 基线 `56a1d5bc7aa667ddca336ad171d9879cbae60e49`。开始时无暂存，24 个已跟踪文件有改动，另有日志模块和前轮报告共 3 个未跟踪文件。保留[原工作区清单和差异统计](../../build_qa/opt23-async/baseline.txt)，以含这些改动的测试版为对照。测试仅用合成数据、固定样例与模拟工具，未改动真实地图，未运行游戏或 HLDS，未打包发布。

## 复现与处理

- `apps/desktop/history_log.cpp` 的 `save`、`locate`。原来从 32 MiB 日志末尾预览中追加消息，导出会漏掉新消息，跳转后再次导出仍丢失。现在单独保存追加内容，分块复制原文，再将消息按追加顺序写在末尾。检查大小和修改时间，发现变化时停止定位和保存，保留已有目标文件。带追加消息的导出拒绝写回原路径。沿途缓存最多 8192 个行号位置。
- `apps/desktop/window.cpp` 的 `launchBuild`、`flushLog`。模拟输出 3 万条进度时，原来文本块持续累积。现在待显示队列保留最近 4096 条或约 52 万字符，单条超长消息单独保留。界面最多 8192 个文本块，字符数超过约 200 万时只留最近一批。完整日志保留在文件中，截断前追加的界面消息也可导出。
- `Window::compile`、`services/compiler/snapshot.cpp` 的 `freezeInputs`。工作台提交磁盘编译时，原来为查找 WAD 在前台读取 MAP。现在后台使用本次读取的同一份 MAP 字节查找资源。保留草稿和历史快照原有路径。
- `Window::showHistory` 激活大报告时原先要同步等待读取及解析。超过 1 MiB 且在上限内时改用单线程后台队列，切换条目后丢弃过期结果。验证先打开大报告再立即打开小报告，旧结果不会覆盖新报告。
- `Window::openBuildAssets` 和 `AssetManager` 将历史资源校验移到后台。`Window::viewFrozenMap` 和 `verifySnapshot` 校验全部文件，只交付前 1 MiB 的 MAP 文本。检查本机编码、UTF-8、天空贴图、碰撞文件及预览范围外的篡改。

## 桌面实测

相同 Windows x64、MSVC 2022、Qt 6.8.1、Ninja Release、GoogleTest 1.15.2。每组按相同顺序跑 3 次，单位为毫秒，取中位数。提交时间从触发操作到调用返回，包括同步的界面准备工作，后台校验、解析或编译完成所需时间另计。

| 操作 | 优化前 | 优化后 |
|---|---:|---:|
| 32 MiB 日志首次定位后，再找第 32769 行 12 次的总耗时 | 230.858 | 2.547 |
| 约 32 MiB 磁盘 MAP 提交编译 | 9.378 | 0.547 |
| 打开含 64 MiB WAD、6 个天空资源和碰撞文件的历史资源窗口 | 57.459 | 8.791 |
| 激活含 96 MiB 空白填充的合法 QA 报告及 32 MiB 日志 | 89.202 | 19.069 |
| 3 万条进度后界面保留的文本块数 | 30008 | 4096 |

历史资源窗口每组首次调用为 112.741 和 61.925 毫秒。未控制系统文件缓存，不推断所有首次打开都能达到中位数。[优化前日志](../../build_qa/opt23-async/before-ui.log)中每轮 3 项失败，分别涉及导出、显示上限和异步返回。[优化后日志](../../build_qa/opt23-async/after-ui.log)中 4 项连续通过 3 轮。单独检查了跳转前后两次导出的完整内容和原文件。

## Vulkan 实测

RTX 5070，1920×1080 离屏读回，8192 个模型实例、32768 个精灵，每轮 192 步固定视点路线。逐帧断言 Vulkan。各跑 2 轮，帧间隔排除首帧且不插入点选或画面哈希，点选另跑同一路线，P95 按排序后向上取整的第 95 百分位计算。计时开关在两次测量中相同。

| 指标 | 优化前中位数 / P95（毫秒） | 优化后中位数 / P95（毫秒） |
|---|---:|---:|
| 帧间隔，383 个 | 9.245 / 10.385 | 9.268 / 10.265 |
| 点选，32 次 | 1.887 / 2.553 | 1.809 / 2.278 |

[帧间隔前](../../build_qa/opt23-async/before-frames.log)和[帧间隔后](../../build_qa/opt23-async/after-frames.log)均没有超过 16.67 毫秒的样本。[点选前](../../build_qa/opt23-async/before-picks.log)、[点选后](../../build_qa/opt23-async/after-picks.log)和[画面检查前](../../build_qa/opt23-async/before-verify.log)、[画面检查后](../../build_qa/opt23-async/after-verify.log)的 32 个命中编号逐项一致。两次画面检查的 12 张图像哈希逐项一致。画面检查各有 12 个间隔超过 16.67 毫秒，计时和校验分开报告。未据此判定渲染速度提升。

[额外连续 20 轮](../../build_qa/opt23-async/soak.log)共 3840 帧，3839 个间隔中位数 9.190 毫秒，P95 为 10.229 毫秒。每轮末帧的堆使用量均为 365080576 字节，纹理缓存均为 100958208 字节，纹理数均为 79。此观察限于同一合成场景和采样时长，无法推断长期显存或真实地图表现。

## 复现命令

在项目根目录使用 VS 2022 x64 开发者环境。测试目录独立，Qt 运行库来自本机依赖。初次增量链接时旧对象与新头文件不一致，补加仅隐藏编译器横幅的 `/nologo` 触发全量重编，再增量构建通过。

```powershell
$b = "build_qa/opt23-async"
New-Item -ItemType Directory -Force -Path "$b/tmp" | Out-Null
$env:TEMP = $env:TMP = "$pwd/$b/tmp"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_FORCE_STDERR_LOGGING = "1"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 6 --target gams_tests gams_ui_tests gams
$env:GAMS_STRESS_DISCARD = "1"
$env:GAMS_ENDURANCE_ASSETS = "$pwd/build_qa/round14/assets"
$env:GAMS_ENDURANCE_CYCLES = "2"
$env:GAMS_QA_DISK_MAP = "1"
& "$b/gams_ui_tests.exe" "--gtest_filter=Desktop.PartialHistory*:Desktop.DiskCompile*:Desktop.HistoryAccepts*:Desktop.HistoryHandles*" --gtest_repeat=3
$env:GAMS_QA_DISK_MAP = $null
foreach ($mode in @("frames","picks",$null)) {
    $env:GAMS_ENDURANCE_MEASURE = $mode
    & "$b/gams_ui_tests.exe" "--gtest_filter=ViewPerformance.VulkanAnimatedEndurance"
}
$env:GAMS_ENDURANCE_CYCLES = "20"
$env:GAMS_ENDURANCE_MEASURE = "frames"
& "$b/gams_ui_tests.exe" "--gtest_filter=ViewPerformance.VulkanAnimatedEndurance"
$env:GAMS_ENDURANCE_MEASURE = $null
$env:GAMS_ENDURANCE_CYCLES = "2"
& "$b/gams_tests.exe" "--gtest_filter=DesktopDependency.*:Adapter.*:Bsp.*:Project.*:MapInfo.*:Qa.*:P15.*:EntityQA.*:MapDocument.*:Fgd.*:EntityIndex.*:CompilerBuild.*:MapDiagnostics.*:SnapshotBuild.*:Wad.*:Sprite.*:AssetIndex.*:Wave.*:SkyBox.*:PlayerClearance.*" "--gtest_output=xml:$b/core.xml"
& "$b/gams_ui_tests.exe" "--gtest_filter=Desktop.History*:Desktop.LargeDiagnostics*:Desktop.ReportPages*:Desktop.OpensArchived*:Desktop.ProjectProbe*:Desktop.EntityWarning*:Desktop.BreakCancels*:Desktop.KeyboardF9*:Desktop.JackShortcuts*:Desktop.RunMapUsesConfigured*:SnapshotDesktop.*:AssetBrowser.*:ResourceBrowser.*:SoundBrowser.*:VulkanLifetime.*:WalkEntities.*:EditorLayoutTest.WindowMessages*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.*DoorChoices*:EditorLayoutTest.EmptyHostage*:EditorLayoutTest.ObjectPropertiesShowsCompactOrigin*:EditorLayoutTest.ChineseWallSwitches*:PointPicking.*:VulkanToolTransparency.*:VulkanFaceSelection.*:ViewPerformance.VulkanStaticMaterial*:ViewPerformance.VulkanSprite*:ViewPerformance.VulkanAnimatedCrowd:Desktop.PartialHistory*:Desktop.MessagesAdded*:Desktop.DiskCompile*:Desktop.DiskBuildResolves*:Desktop.LargeReportCannot*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*" "--gtest_output=xml:$b/ui.xml"
```

## 验收与边界

修正等待时机后，[整组界面复测](../../build_qa/opt23-async/ui-final.xml) 184 项全部通过，[详细日志](../../build_qa/opt23-async/ui-final.log)保留各项结果。与核心测试合计 401 项通过，4 项跳过，0 项失败。另有 6 项默认停用。单独运行的 Vulkan 路线测试通过，未并入上述数字，重复测量也未重复计数。

[核心回归](../../build_qa/opt23-async/core.xml)选中运行 221 项，217 项通过，4 项跳过。[日志](../../build_qa/opt23-async/core.log)中跳过的用例需要本地 SDHLT、配套输入或 VHLT，覆盖刷体上限、光照样式、续编外部纹理和 WAD 优先级。未下载或替换编译器。

[首次界面回归](../../build_qa/opt23-async/ui.log)中 183 项通过，1 项失败。8193 条诊断的测试在提交后台读取后立即检查列表，实际为 0 行。仅调整该测试的等待时机，保留首屏 512 行、第 9 页唯一一条对应日志第 8193 行、再次打开回到首页等断言。使用 `gams_ui_tests.exe --gtest_filter=Desktop.LargeDiagnostics* --gtest_repeat=5` [连跑五次](../../build_qa/opt23-async/pagination.log)均通过，调用返回中位数为 7.330 毫秒，含等待首屏显示的中位数为 37.457 毫秒。测试等待包含事件循环的轮询间隔。

回归包含 MAP 和 F5 保存旧 OpenGL 选项后仍选用 Vulkan、BSP 浏览、纹理首次绘制前释放、场景切换、F5 碰撞、FGD 旧值与默认值及 origin 原值保留。测试目录未找到名称含 OpenGL 的文件。[测试程序（已清理）](refine-1224.md#archive-opt23-async) SHA-256 为 `F173795FE2DAB99F606F63DE520F89D5C406E6EFF2267A94680E6CA17688CA00`。移除进程环境中开发用 Qt 搜索路径后执行 `gams.exe --smoke-test` 并等待进程结束，[启动自检](../../build_qa/opt23-async/smoke.log)退出码为 0。

首次远距离定位、读取日志尾部 2 MiB 和导出仍会同步访问磁盘。大小及修改时间均未变化的原文件替换无法用这两项检测。大报告仍整份解析，x64 上限 256 MiB，x86 上限 96 MiB。填充样本不能代表大量真实诊断项的内存峰值。未验证 x86、真实编译器、真实地图、游戏内帧率或发布包。

## 清理

先保存报告，再按[本轮文件清单](../../build_qa/opt23-async/rebuildable.csv)核对项目路径、链接、大小和占用情况。清理 419 个编译对象、静态库、中间资源、可重建缓存和冗余编译输出，逐项确认已移除，按文件长度合计 587577927 字节（560.36 MiB）。未测文件系统实际分配单元变化。保留两轮测试版、运行依赖、回归日志和测量数据。清理后主程序哈希未变，[再次启动自检](../../build_qa/opt23-async/smoke-clean.log)退出码为 0。
