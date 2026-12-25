# 实体百科中文属性详解回归

2026-12-19，Windows x64、MSVC 2022、C++20、Qt 6 Widgets、Ninja、Release、GoogleTest。起点为 `8d95164`，无已暂存差异。保留此前两轮百科和混合框选、边界、测试及文档改动。仅在本轮新建的 `build_qa/guide-fields` 中构建[测试版（已清理）](refine-1224.md#archive-guide-fields)。

## 实测

- [最终回归 41 项全部通过](../../build_qa/guide-fields/final.xml)，其中 14 项为百科用例。另保留[运行日志](../../build_qa/guide-fields/final.log)。测试使用内置资源、合成草稿和测试夹具。
- 用读取器枚举 [15 份游戏定义](../../resources/fgd)和 [2 份工具定义](../../resources/fgd-locales)。排除基类，按当前类展开继承后的属性计数，包含 CS 两种语言及跨实体重复。共 32,941 处，32,435 处无冲突，506 处被读取器标记为冲突。逐项检查中文含义、范围、示例非空，枚举和标志位值来自当前定义，RGB 分量在 0～255 内。冲突时只用保留的单项声明核对示例格式，原有冲突标志仍然生效。
- [中文属性表](../../resources/tutorials/entity_fields.zh-CN.json)有 1,828 条说明、320 个标签别名和 1,175 个选项译名。用 Python 检查 JSON 无重复键、条目长度及别名目标。[游戏选项清单](../../build_qa/guide-fields/labels.json)来自临时的 [FGD 读取器统计](../../build_qa/guide-fields/inspection.xml)。其中 436 个不同的游戏开关标签有中文对照，计入工具定义后测试记录 438 个。其他下拉选项保留原标签，常见项附中文译名。
- [自动关门](../../build_qa/guide-fields/door-wait.png)标出 `-1` 的效果。[灯光](../../build_qa/guide-fields/light.png)区分三色分量和亮度。[门的开关](../../build_qa/guide-fields/door-flags.png)展示冲突来源和参考选项。[合成草稿](../../build_qa/guide-fields/fields.png)检查空值、零值、重复键和文字转义。另核对同一键 `health` 在投票和环境音中的不同用法、中文搜索、示例搜索与草稿原始字节。

## 测试过程

1. 普通 PowerShell 没有将 CMake 加入 PATH。切换到 MSVC 2022 x64 开发者环境后配置和构建成功。先新增用例，用旧实现[复现缺少说明、范围和示例](../../build_qa/guide-fields/before.log)。
2. [首轮 13 项通过](../../build_qa/guide-fields/first.xml)，但没有检查冲突声明的具体内容。加入标志翻译和冲突参考说明后，[第二轮 14 项中有 2 项失败](../../build_qa/guide-fields/second.log)。发现有 13 处冲突属性缺少标签映射，冲突开关未展示选项名，且读取器按设计拒绝直接校验冲突字段。
3. 补全对应标签，冲突时显示保留声明的来源及选项。测试分别验证原始冲突仍被拒绝、示例符合该单项声明。合成自定义类验证冲突不产生当前选项，空字符串与显式 0 可区分。最终回归包含语言切换、中文 FGD、新手引导和地图助手相关测试。

## 复现

在项目根目录的 MSVC 2022 x64 开发者 PowerShell 中执行。只检查实体百科时可将筛选条件换为 `EntityGuide.*`。

```powershell
$qa = "$PWD/build_qa/guide-fields"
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

保存报告后，按本轮[清单](../../build_qa/guide-fields/cleanup.csv)核对路径、文件大小及重解析点，逐项移除编译中间文件、重复构建输出、重复截图及缓存。按删除后确认不存在的 419 个文件长度合计释放 523,103,012 字节（498.87 MiB）。保留测试版、运行依赖、测试日志、选项清单与截图。清理后不设置截图目录，运行 `gams_ui_tests.exe --gtest_filter=EntityGuide.*`，[14 项全部通过](../../build_qa/guide-fields/postcleanup.xml)。

## 范围限制

新讲解用于简体中文界面。格式、选项及已知特例依据项目内置定义整理。FGD 没有明示硬性上下限时，示例用于演示写法，不能证明游戏运行边界。冲突属性只列读取器保留的声明，不合并其他声明。自定义或未知键按已知类型和原值提示，不保证专用含义。未逐条在游戏内验证实际效果，未使用真实地图、启动游戏或 HLDS。未做 x86、全项目和性能测试，无性能估算。没有打包或发布。
