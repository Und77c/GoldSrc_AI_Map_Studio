# 地图助手的功能说明与演示

2026-12-20，Windows x64，MSVC 2022，Qt 6.8.1，Ninja Release，GoogleTest 1.15.2。基线为 main 的 56a1d5b，原有 30 个跟踪文件改动、4 个未跟踪文件，无暂存。沿用工作区已有改动。只使用合成数据和内置练习样例，未操作真实地图、启动游戏或打包发布。

## 实测

- [改动前](../../build_qa/assistant-guide-1220/before.log)两个新用例均未找到入口。原来已有基础操作菜单与单工具演示，进入日常助手后需要先找到相关问题或菜单。反馈未附具体操作录像，无法断定这是全部原因。
- [首次接入](../../build_qa/assistant-guide-1220/after.log)目录用例通过。新练习图已经打开，但测试在窗口恢复布局前就查找进度条，导致失败。核对 `editor_window.cpp` 的零延迟定时器后，让测试处理已排队事件再检查。[修正后](../../build_qa/assistant-guide-1220/focused.log)两项通过。
- [第一轮界面回归](../../build_qa/assistant-guide-1220/guide.xml)和[明细](../../build_qa/assistant-guide-1220/guide.log)共 161 项通过，3 项跳过。随后把可播放项排到前面，补充每项演示的观察要点。对照[默认目录](../../build_qa/assistant-guide-1220/operation-home.png)与[搜索画墙](../../build_qa/assistant-guide-1220/operation-guide.png)，后者在用例里将方块工具改为 Ctrl+Alt+B。
- [最终专项测试](../../build_qa/assistant-guide-1220/focused-final.log)两项通过。逐项检查 88 项操作的步骤显示、12 个可播放入口和 6 个分类，验证问句、空结果、快捷键、文字翻页入口、单项演示新开练习图以及原草稿修订不变。放灯可播放，放出生点只显示文字。
- [测试程序（已清理）](refine-1224.md#archive-assistant-guide-1220)执行 [启动自检](../../build_qa/assistant-guide-1220/smoke.log)退出码为 0。测试目录中未发现名称含 OpenGL 的文件。

最终[回归结果](../../build_qa/assistant-guide-1220/final.xml)和[日志](../../build_qa/assistant-guide-1220/final.log)包含 164 项，161 项通过、0 项失败、3 项跳过。通过项包括 11 个工具的连续演示、练习图暂停与撤销、旧 OpenGL 设置下 MAP 和 F5 使用 Vulkan。未启用的三项性能测试为 CardPaintAndMemory、CoachTurnTiming 和 VulkanComparison。专项复跑未重复计数。

## 复现命令

在项目根目录的 VS 2022 x64 开发者 PowerShell 运行。旧版对照为加入两项测试后、接入入口之前的同名过滤器。

```powershell
$b = "build_qa/assistant-guide-1220"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_BEGINNER_QA = "$pwd/$b"
& "$b/gams_ui_tests.exe" "--gtest_filter=BeginnerGuide.OperationGuide*"
$env:GAMS_BEGINNER_QA = $null
& "$b/gams_ui_tests.exe" "--gtest_filter=BeginnerGuide.*:FirstMapLessons.*:MapAssistant.*:AssistantQuestions.*:AssistantFollowUp.*:AssistantGoals.*:AssistantAcceptance.*:AssistantEvidence.*:StructureRepair.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice" "--gtest_output=xml:$b/final.xml"
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 范围与未验证项

本次目录仅用于中文界面，沿用内置练习图演示。12 个入口使用 11 个工具，放置实体和放灯共用演示。未增加自动编译或代替用户修改当前地图的操作。未逐一完整播放所有单项入口，未进行真人新手可用性测试，不能据此估算理解率、节约时间或性能提升。未验证 x86 和发布包。

## 清理

保存报告后按[本轮清单](../../build_qa/assistant-guide-1220/rebuildable.csv)逐个核对路径、父目录链接、文件大小和占用，清理编译对象、静态库、生成资源、重复构建输出和缓存共 402 个文件。按文件长度合计 552286473 字节（526.70 MiB），未测文件系统分配单元变化。保留程序、运行依赖、测试、日志和两张截图。清理后[启动自检](../../build_qa/assistant-guide-1220/smoke-clean.log)仍返回 0，程序 SHA-256 保持为 9716687681B7896D42EA6A1C8B06E5B0E90601887ABE3A35AAB75C19B498CE6A。
