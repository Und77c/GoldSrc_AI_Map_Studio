# 离线实体百科回归

2026-12-19，Windows x64、MSVC 2022、Qt 6 Widgets、Ninja、Release、GoogleTest。起点为 `8d95164`。工作区原有混合框选、二维边界的代码、测试、README、开发记录及未跟踪的 `mixed-grid.md`，本轮保留。没有已暂存差异。测试只读内置 FGD、教程和合成草稿，使用新目录 `build_qa/guide-goldsrc`。

## 内容与依据

[Valve Developer Community 的 Point entity](https://developer.valvesoftware.com/wiki/Point_entity) 是一篇标为草稿的 Source 页面。参照其中的放置方式及目标点、生成位置、镜头、视觉、声音、灯光分类，按当前 GoldSrc FGD 的点类和固体类展示。未从网页导入 Source 类名、属性或脚本。模型示例另核对 [The303 的 Prop Placement in Map](https://the303.org/tutorials/gold_mdl_comp.htm)。示例中的模型路径不对应随附文件。

按 [教程索引](../../resources/tutorials/catalog.json) 查实体主题，以 [阅读索引](../../resources/tutorials/reading.json) 的网址和 SHA-256 校验本机正文后，核对 Hammer 3.4《Creating Entities》、The303《GoldSrc Sprite Tutorial》和 TWHL 的《Counter-Strike mapping》《Laser and Beam Effects》《Teleporters》。这些资料分别用于核对放置、精灵、出生点、光束和传送的讲解。当前草稿的实际属性仅来自测试输入。

## 实测

- 最终 [36 项全部通过](../../build_qa/guide-goldsrc/final.xml)，其中 9 项为实体百科专项。保留[回归日志](../../build_qa/guide-goldsrc/final.log)。
- 旧程序运行新增的三项检查，[均失败](../../build_qa/guide-goldsrc/before.log)。按用途找不到 cycler，点实体没有参考链接，自定义实体首页没有字段说明。
- CS 及编译工具首轮 [8 项通过](../../build_qa/guide-goldsrc/first.xml)。扩至半条命并检查中英文示例和推荐字段后，[36 项中有 1 项失败](../../build_qa/guide-goldsrc/second.log)。两个条目示例相同，且 monster_barnacle 没有 angles。分别改写示例，并改用 FGD 的 sequence 预览字段。修正后 [23 项快速回归通过](../../build_qa/guide-goldsrc/regression.xml)。
- 半条命 198 类、CS 中英文各 120 类、ZHLT 12 类、SDHLT 14 类。去掉基类，再按类型和类名去重，共 168 个点实体和 62 个固体类（含 worldspawn）。检查各类对应的分类、原教程或双语说明和示例。推荐属性必须在至少一份对应定义里存在，显示时只链接当前 FGD 中无冲突的字段。
- 实际点按 [cycler 的 model 链接](../../build_qa/guide-goldsrc/cycler.png) 跳到属性页，搜索相对路径，返回原来选中的 light，原始地图字节一致。核对[深色模拟配色](../../build_qa/guide-goldsrc/dark.png)、[原有门专题](../../build_qa/guide-goldsrc/overview.png)、[草稿属性](../../build_qa/guide-goldsrc/fields.png)及[声音专题](../../build_qa/guide-goldsrc/sound.png)。外部网址仅检查文档中的链接，测试不启动浏览器。

## 复现

在项目根目录的 MSVC 2022 x64 开发者 PowerShell 执行。完整回归含百科、语言资源、FGD、新手引导和助手相关用例。

```powershell
$qa = "$PWD/build_qa/guide-goldsrc"
New-Item -ItemType Directory -Force $qa
$env:TEMP = $env:TMP = $qa
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 10
$env:GAMS_GUIDE_CAPTURE = $qa
& "$qa/gams_ui_tests.exe" "--gtest_filter=EntityGuide.*:BeginnerGuide.*:Desktop.ChineseFgd*:EditorLayoutTest.Language*:EditorLayoutTest.ChineseFgd*:EditorLayoutTest.SparseLight*:AssistantQuestions.M23BrowseEveryGuide*:AssistantQuestions.LocalizedExamples*:AssistantQuestions.SwitchingMapClearsQuestions*:AssistantEvidence.BundledManual*" "--gtest_output=xml:$qa/final.xml"
```

## 清理与复核

按本轮[文件清单](../../build_qa/guide-goldsrc/cleanup.csv)逐个核对路径和长度，移除 413 个编译中间文件、重复的构建输出与缓存。按删除后确认不存在的文件长度计算，共释放 521,144,672 字节（497.00 MiB）。保留测试程序、运行依赖和报告证据。清理后运行 `gams_ui_tests.exe --gtest_filter=EntityGuide.*`，[9 项全部通过](../../build_qa/guide-goldsrc/postcleanup.xml)。

## 范围限制

未逐个在游戏中验证运行效果，未启动游戏或 HLDS，未使用真实地图。未做 x86、全项目或性能测试，无性能估算。其他模组的独有类按当前定义展示，未逐项撰写专用例子。新增示例为中英文，日、韩、俄采用英文回退。仅保留 [x64 测试版（已清理）](refine-1224.md#archive-guide-goldsrc)，未打包或发布。
