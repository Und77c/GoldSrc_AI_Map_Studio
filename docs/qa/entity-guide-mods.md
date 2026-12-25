# 模组专属实体百科回归

2026-12-19，Windows x64、MSVC 2022、Qt 6 Widgets、Ninja、Release、GoogleTest。起点为 `8d95164`，工作区原有混合框选、二维边界、[上一轮实体百科](entity-guide-goldsrc.md)及对应的测试、文档和资源，均保留。开始时没有已暂存差异。仅在新目录 `build_qa/guide-mods` 构建[测试版（已清理）](refine-1224.md#archive-guide-mods)。

## 实测覆盖范围

根据[内置 FGD](../../resources/fgd) 读取器生成的[类和字段清单](../../build_qa/guide-mods/fgds.json)，按小写类名和点／固体类型核对[通用表](../../resources/tutorials/entity_guide.json)和[模组表](../../resources/tutorials/mod_entities.json)。15 份游戏定义中，CS 中英文各 120 类、Half-Life 198 类都已有说明。下表排除基类，保留原 FGD 中的 TFC 分隔行。「补缺」为通用表中没有的条目，跨模组可重名。「专用改写」为原表已有、这次单独编写的模组用法。

| 内置配置 | FGD 条目 | 补缺 | 专用改写 |
|---|---:|---:|---:|
| Blue Shift | 197 | 6 | 0 |
| Counter-Strike Condition Zero Deleted Scenes | 275 | 151 | 1 |
| Day of Defeat | 170 | 75 | 0 |
| Deathmatch Classic | 113 | 19 | 0 |
| Firearms | 109 | 10 | 0 |
| Opposing Force | 270 | 77 | 0 |
| Ricochet | 123 | 7 | 0 |
| Spirit of Half-Life | 266 | 72 | 0 |
| Sven Co-op 4.8 | 285 | 90 | 3 |
| Team Fortress Classic | 119 | 21 | 1 |
| The Specialists | 148 | 29 | 0 |
| They Hunger | 212 | 22 | 2 |

共 579 条补缺和 7 条专用改写。去重并排除 TFC 的 `_halflife_entities_below_` 分隔行，新增 472 种点实体、42 种固体实体。加上原有 230 种（含编译工具），共 744 种。日、韩、俄界面沿用新增条目的英文内容。

## 回归结果

- 加入来源记录后先运行临时清单导出和新增的切换用例。[清单导出成功，切换用例失败](../../build_qa/guide-mods/before.log)。固体降雨没有范围说明，搜「发起投票」找不到 Sven 的 `trigger_vote`。清单导出用例随后替换为全表检查。
- [首轮百科 11 项通过](../../build_qa/guide-mods/first.xml)。逐项显示模组表中 586 组中英文说明，检查来源、类型、用途、示例、放置方式与推荐字段链接，验证模组内示例不重复。复核后调整了弹药说明的英文措辞和中英文重复句号。
- [FGD 单元测试 7 项通过](../../build_qa/guide-mods/unit.xml)，覆盖入口文件、相对包含文件和内存文本的类来源。
- [投票示例截图](../../build_qa/guide-mods/vote.png)显示问题、时长、通过百分比及结果目标。切换 CS、Day of Defeat 与 Spirit 时核对 `env_rain` 的放置方式。切换 Spirit 和 Sven 时核对 `trigger_changevalue` 选择属性的键名。合成同名 `trigger_vote` 只显示本地字段，不套用 Sven 说明。
- 最终[界面回归 38 项全部通过](../../build_qa/guide-mods/final.xml)，含百科、中文 FGD、语言切换、新手引导和助手相关用例，保留[运行日志](../../build_qa/guide-mods/final.log)。

## 复现

在项目根目录的 MSVC 2022 x64 开发者 PowerShell 执行。下列命令合并列出测试版、界面和单元测试的构建目标。仅运行百科专项可将界面测试筛选器换为 `EntityGuide.*`。

```powershell
$qa = "$PWD/build_qa/guide-mods"
New-Item -ItemType Directory -Force $qa
$env:TEMP = $env:TMP = $qa
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams gams_tests -j 10
& "$qa/gams_tests.exe" "--gtest_filter=Fgd.*" "--gtest_output=xml:$qa/unit.xml"
$env:GAMS_GUIDE_CAPTURE = $qa
& "$qa/gams_ui_tests.exe" "--gtest_filter=EntityGuide.*:BeginnerGuide.*:Desktop.ChineseFgd*:EditorLayoutTest.Language*:EditorLayoutTest.ChineseFgd*:EditorLayoutTest.SparseLight*:AssistantQuestions.M23BrowseEveryGuide*:AssistantQuestions.LocalizedExamples*:AssistantQuestions.SwitchingMapClearsQuestions*:AssistantEvidence.BundledManual*" "--gtest_output=xml:$qa/final.xml"
```

## 清理与复核

保存报告和证据后，按本轮[文件清单](../../build_qa/guide-mods/cleanup.csv)核验路径、文件大小及重解析点。逐个删除编译中间文件、重复构建输出、缓存和重复截图。按确认已删除的 446 个文件长度合计，释放 556,162,229 字节（530.40 MiB）。保留当前测试版、运行依赖、日志、投票截图与原始字段清单。

清理后不再设置截图目录，重跑 `gams_ui_tests.exe --gtest_filter=EntityGuide.*` 和 `gams_tests.exe --gtest_filter=Fgd.*`。[百科 11 项](../../build_qa/guide-mods/postcleanup.xml)和 [FGD 7 项](../../build_qa/guide-mods/postunit.xml)均通过。

## 范围限制

实测只使用内置定义、教程、合成草稿和测试夹具。未使用真实地图，未启动游戏或 HLDS，未验证游戏内实际效果、其他版本的模组、x86 和全项目回归。未进行性能测量或估算。仅构建本地测试版，未打包、发布。
