# 中文地图助手案例跟练

2026-12-20。以 main 的 56a1d5b 和现有工作区为起点，保留 36 个已修改文件、5 个未跟踪文件及上轮测试版。无暂存。本轮仅使用内置练习图、合成地图及现有测试样例，未启动游戏或 HLDS，未改动真实地图，未打包。

## 教程依据

按 [catalog.json](../../resources/tutorials/catalog.json) 的主题匹配 [reading.json](../../resources/tutorials/reading.json) 中的 URL，从本机 `%LOCALAPPDATA%/GAMS/tutorial-reading/v1/<sha256>.txt` 读取正文。下表为已核对的 SHA-256 前 12 位，全文哈希与索引一致。复现见[本机原文与离线复现](../../services/tutorials/README.md#本机原文与离线复现)。

| 教程与原文哈希前缀 | 本轮采用的经验 |
| --- | --- |
| [How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) · 523027b12e67 | 用房间本身的墙体封闭空间。排查缝隙和室外实体，不用额外外壳遮住错误。 |
| [Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) · 721d6ed8db0a | 出生点、灯按位置放置，门依赖固体形状。 |
| [The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting) · 31a7f36116f0 | 分开理解颜色和强度。 |
| [Doors](https://twhl.info/wiki/page/Tutorial:_Doors) · edbb935e4d43 | 给门命名，由按钮触发。验证门运动时还要检查使用方式。 |
| [Playtesting](https://book.leveldesignbook.com/process/blockout/playtesting) · 209272f73d7f | 让学习者尝试走动和通过门洞，观察结果。 |

## 练习图与本轮实测

- [旧版对照](../../build_qa/assistant-lessons-1220/baseline.log)中两个测试因缺少案例入口和本步详解失败。[首次接入](../../build_qa/assistant-lessons-1220/focused.log)后两个测试通过。
- [新增短课的首次结果](../../build_qa/assistant-lessons-1220/starter.log)中，跳过贴图也跳过了原有「全图」提示。合成房间的出生点放到了 0 0 0，检查报告该点在室外或边界，参考位置为 -8 0 53。这些坐标只适用于该次样例。
- [修正后](../../build_qa/assistant-lessons-1220/verified.log)三项通过。高度不在室内时先提示「全图」，由用户点按。新测试使用编辑器控件画方块、掏空、放出生点，未换墙面贴图、未编译，进度达到 2/2。撤销后回到 1/2，本步详解选中出生点。完整课继续检查贴图、放灯、属性和编译设置入口。
- 新建三种练习图，检查原图修订不变。门课使用 door-walk.map。选中、连接、试门是三页讲解，不替代原有四项检查。实际门的运动要由用户在 F5 里观察。
- 截图包括[新手引导](../../build_qa/assistant-lessons-1220/welcome.png)、[两步入门](../../build_qa/assistant-lessons-1220/lesson-0.png)、[墙面贴图](../../build_qa/assistant-lessons-1220/lesson-1.png)、[试门](../../build_qa/assistant-lessons-1220/lesson-2.png)及[完整课的出生点提示](../../build_qa/assistant-lessons-1220/spawn.png)。
- [测试版（已清理）](refine-1224.md#archive-assistant-lessons-1220)的[启动自检](../../build_qa/assistant-lessons-1220/smoke.log)退出码为 0。

[完整回归](../../build_qa/assistant-lessons-1220/lessons.xml)和[逐项日志](../../build_qa/assistant-lessons-1220/lessons.log)共 198 项，195 项通过、0 项失败、3 项跳过。通过的检查包含三个案例入口、短课完成和撤销、六步课到编译设置、11 个工具连续演示、门课连接、旧 OpenGL 设置下 MAP 和 F5 使用 Vulkan。三个未启用的性能项目为 CardPaintAndMemory、CoachTurnTiming、VulkanComparison。

## 命令与环境

Windows x64，MSVC 2022，Qt 6.8.1，Ninja Release，GoogleTest 1.15.2。在开发者 PowerShell 项目根目录执行。专项测试与回归重复的项目不重复计数。

```powershell
$b = "build_qa/assistant-lessons-1220"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_BEGINNER_QA = "$pwd/$b"
& "$b/gams_ui_tests.exe" "--gtest_filter=BeginnerGuide.CaseLessons*:BeginnerGuide.RealControlsAdvance*"
$env:GAMS_BEGINNER_QA = $null
& "$b/gams_ui_tests.exe" "--gtest_filter=BeginnerGuide.*:FirstMapLessons.*:DoorLesson.*:DoorGuidance*.*:WorkshopLessons.*:LessonFocus.*:MapAssistant.*:AssistantQuestions.*:AssistantFollowUp.*:AssistantGoals.*:AssistantAcceptance.*:AssistantEvidence.*:StructureRepair.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice" "--gtest_output=xml:$b/lessons.xml"
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 未验证项

只提供中文案例。未进行真人新手可用性测试，不估算学习效果或节省时间。未在本轮逐页点击每项单独播放入口，未用真实编译器验证成品光照、游戏内行为、x86 或发布包。

## 清理

保存报告后，按[文件清单](../../build_qa/assistant-lessons-1220/rebuildable.csv)核对项目路径、父目录链接、文件长度和占用情况，移除 415 个编译中间文件、重复输出、缓存和多余截图。按文件长度实测共 554739912 字节（529.04 MiB），未测磁盘分配单元。保留测试版、依赖、测试、报告、日志和五张截图。清理后[启动自检](../../build_qa/assistant-lessons-1220/smoke-clean.log)退出码为 0，主程序 SHA-256 仍为 4917B6A561A8C4A6CB08AD089BCCDA6483E35FC7A2915276D208571EC2098B38。
