# The303 与 TWHL 中文教程

2026-12-20，main 起点 56a1d5b，使用已有工作区。动手前有 40 个跟踪文件改动、7 个未跟踪文件，无暂存。保留此前两版地图助手与其他模块的改动。仅使用本机教程资料、内置练习图和合成样例。没有改写真实地图、启动游戏或 HLDS、安装编译器或打包。

## 原文核对和教学取舍

从 [catalog.json](../../resources/tutorials/catalog.json) 取 THE303 的 12 篇、TWHL 的 11 篇，用各自 URL 在 [reading.json](../../resources/tutorials/reading.json) 找 SHA-256，逐篇核对本机缓存并阅读相关段落。23 份正文哈希均匹配。[核验清单](../../build_qa/tutorial-lessons-1220/reading-check.csv)含文章名、网址、完整哈希和自测参考答案。[离线复现](../../services/tutorials/README.md#本机原文与离线复现)

- The303 的 [Creating Basic Textures](https://www.the303.org/tutorials/gold_texture_p1.htm) 和 [Creating Masked Transparent Textures](https://www.the303.org/tutorials/gold_texture_p2.htm) 用来讲纹理包与镂空材质。练习要求分别观察砖缝、网孔和碰撞。开关与动画帧分别参考 [Creating Toggled Textures](https://www.the303.org/tutorials/gold_texture_p5.htm) 和 [Creating Animated Textures](https://www.the303.org/tutorials/gold_texture_p4.htm)。
- TWHL 的 [Doors](https://twhl.info/wiki/page/Tutorial:_Doors)、[Multi_manager](https://twhl.info/wiki/page/Tutorial:_Multi_manager) 和 [Multisource](https://twhl.info/wiki/page/Tutorial:_Multisource) 用来讲信号方向、相对延时与门的解锁条件。灯光题取材于 [The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting)。
- 界面复用已有中文步骤。新增的[练习和自测](../../resources/tutorials/lessons.zh-CN.json)与八幅示意图由 GAMS 编写。图中示例不读取用户的地图，也不能用来判断当前地图已通过检查。自测只核对用户选项，切换文章会清空反馈。

## 本轮实测

- [接入前](../../build_qa/tutorial-lessons-1220/before.log)目录入口和两处延伸阅读测试都未通过。[接入后](../../build_qa/tutorial-lessons-1220/focus.log)、[加入示意图后](../../build_qa/tutorial-lessons-1220/diagrams.log)、[最终专项测试](../../build_qa/tutorial-lessons-1220/verified.log)均为三项通过。遍历两个站点的文章，核对标题、链接、索引哈希前缀、两种答案的反馈、图片资源、筛选无结果、跳转返回及原草稿修订。另核对 33 个关联标题都能在基础操作中找到。
- 界面查看了 [The303 砖缝示意](../../build_qa/tutorial-lessons-1220/the303.png)、[TWHL 拆分凸固体](../../build_qa/tutorial-lessons-1220/twhl.png)、[按钮控制门](../../build_qa/tutorial-lessons-1220/door.png)、[操作说明](../../build_qa/tutorial-lessons-1220/operation-guide.png)和[案例的延伸阅读](../../build_qa/tutorial-lessons-1220/lesson-1.png)。[测试版（已清理）](refine-1224.md#archive-tutorial-lessons-1220)的[启动自检](../../build_qa/tutorial-lessons-1220/smoke.log)退出码为 0。

[教程检索测试](../../build_qa/tutorial-lessons-1220/core.xml)及[日志](../../build_qa/tutorial-lessons-1220/core.log)中 7 项均通过。[界面回归](../../build_qa/tutorial-lessons-1220/tutorials.xml)及[日志](../../build_qa/tutorial-lessons-1220/tutorials.log)中 196 项通过、3 项跳过，含三个教学入口、11 个工具连播和旧 OpenGL 设置下 MAP、F5 使用 Vulkan 的验证。未启用的性能测试是 CardPaintAndMemory、CoachTurnTiming、VulkanComparison。合计 203 项通过、0 项失败，专项复跑不重复计数。

## 复现

Windows x64，MSVC 2022，Qt 6.8.1，Ninja Release，GoogleTest 1.15.2。在 VS 2022 开发者 PowerShell 的项目根目录运行。

```powershell
$b = "build_qa/tutorial-lessons-1220"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
cmake --build $b -j 5 --target gams_tests
$env:GAMS_BEGINNER_QA = "$pwd/$b"
& "$b/gams_ui_tests.exe" "--gtest_filter=BeginnerGuide.SourceLessons*:BeginnerGuide.OperationGuideFinds*:BeginnerGuide.CaseLessonsPreview*"
$env:GAMS_BEGINNER_QA = $null
& "$b/gams_ui_tests.exe" "--gtest_filter=BeginnerGuide.*:FirstMapLessons.*:DoorLesson.*:DoorGuidance*.*:WorkshopLessons.*:LessonFocus.*:MapAssistant.*:AssistantQuestions.*:AssistantFollowUp.*:AssistantGoals.*:AssistantAcceptance.*:AssistantEvidence.*:StructureRepair.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice" "--gtest_output=xml:$b/tutorials.xml"
& "$b/gams_tests.exe" "--gtest_filter=TutorialReading.*" "--gtest_output=xml:$b/core.xml"
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 未验证项

测试未调用外部浏览器，未验证两个站点当前页面的可用性和版本变化。没有让真人新手完成练习，不能估算学习效果。未验证目标游戏内的视觉、碰撞和机关效果，未测 x86 和发布包。

## 清理

保存报告后按[清单](../../build_qa/tutorial-lessons-1220/rebuildable.csv)逐项检查路径、父目录链接、文件大小和占用，移除本轮 436 个编译中间文件、缓存、重复输出和多余截图。按文件长度共 591943489 字节（564.52 MiB），未测分配单元变化。保留测试版和依赖、日志、五张截图和来源核验数据。清理后[再次启动自检](../../build_qa/tutorial-lessons-1220/smoke-clean.log)退出码 0，主程序 SHA-256 仍为 579E713CD089961ABA278BBC6452D96EC256157881316E66DE226835A8BFE313。
