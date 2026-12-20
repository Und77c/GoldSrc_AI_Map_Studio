# 实体百科 · 内置属性定义复核

2026-12-19，Windows x64，MSVC 2022、Qt 6 Widgets、Ninja、GoogleTest，Release 配置的本地测试版。基于 8d95164 和工作区已有改动。仅用内置定义、固定样例、合成草稿和临时配置。

## 实测

[修复前的 506 项清单](../../build_qa/guide-conflicts/before.json)按 FGD 路径、实体类、属性键比对[修复后的 397 项清单](../../build_qa/guide-conflicts/verified/final.json)。去掉 Sven Co-op 4.8 的 109 项，两份键集完全相同。保留的 397 项都有中文说明、取值范围、示例和效果。240 项是开关集合，157 项是其他属性。16 份定义中共检查 28,533 个继承展开后的字段，剩余定义冲突为 0。字段按各文件分别计数，包含 CS 中英文两份及两套编译工具。实体按类别和类名去重，忽略 TFC 分隔项后共 690 种。

| 游戏或模组 | 处理数 | 其中开关集合 |
|---|---:|---:|
| Counter-Strike Condition Zero Deleted Scenes | 129 | 14 |
| Spirit of Half-Life | 54 | 48 |
| Opposing Force | 35 | 32 |
| They Hunger | 35 | 32 |
| Half-Life | 32 | 23 |
| Blue Shift | 21 | 20 |
| Counter-Strike（中英文各 8 项） | 16 | 16 |
| Day of Defeat | 16 | 11 |
| Team Fortress Classic | 16 | 5 |
| Deathmatch Classic | 14 | 13 |
| The Specialists | 11 | 10 |
| Firearms | 9 | 8 |
| Ricochet | 9 | 8 |

旧预设、自动模型路径和专属百科已撤下，原始 FGD 留作项目归档，不编入测试版。旧预设仅引用已撤下的资源时，读取配置回到 Counter-Strike。混合配置仍读取本机 FGD。外部同名文件的冲突诊断继续生效。测试没有修改用户的设置或地图。

## 核对方法和适用范围

- [内置 FGD](../../resources/fgd)提供字段类型、枚举、缺省值及注释。[合并规则](../../core/fgd/bundled_fields.cpp)按实体和来源限定。可共用的位合并，重复位只列一次。[中文说明与示例](../../resources/tutorials/entity_fields.zh-CN.json)结合实体用途解释同名键。
- [旋转门截图](../../build_qa/guide-conflicts/verified/rotation.png)中，`spawnflags = 3` 同时选中初始开启和反向旋转。核对了 [Valve 门开关定义](https://github.com/ValveSoftware/halflife/blob/master/dlls/doors.h#L17-L27)和 [ReGameDLL_CS 旋转门实现](https://github.com/rehlds/ReGameDLL_CS/blob/master/regamedll/dlls/doors.cpp#L829-L843)。推力触发器的专用位参考 [CS 触发逻辑](https://github.com/rehlds/ReGameDLL_CS/blob/master/regamedll/dlls/triggers.cpp#L1543-L1602)。
- 计数器接受信号，去掉继承的接触条件。通用角色的位 4 表示非固体，绊雷使用自身的启动位。分别核对 [Valve 计数器](https://github.com/ValveSoftware/halflife/blob/master/dlls/triggers.cpp#L1138-L1191)、[通用角色](https://github.com/ValveSoftware/halflife/blob/master/dlls/genericmonster.cpp#L110-L120)和[绊雷](https://github.com/ValveSoftware/halflife/blob/master/dlls/tripmine.cpp#L103)。[DoD 定义](../../resources/fgd/Day%20of%20Defeat/dod.fgd)注明 Barney 默认友好，2048 反转后攻击玩家。
- Opposing Force 的 `func_plat.speed` 有 100 和 50 两处声明，不推断缺省值。示例显式填 100，行程 200 个单位约 2 秒是按匀速估算。原表未注明的数值上限、CZ 删除片段里标为问号的按钮位等保留不确定性。示例通过定义校验不代表所有模组的运行时行为均已验证。

## 过程和复现

[基线日志](../../build_qa/guide-conflicts/before.log)的两个新增用例复现旋转门缺少位 1 和 506 处冲突。首次[增量结果](../../build_qa/guide-conflicts/first.log)出现异常统计，头文件变更后的混合产物不作为结论。切换到独立 verified 目录并指定英文编译输出。[重建时的过渡结果](../../build_qa/guide-conflicts/verified/rebuilt.log)仍含旧内置资源，两个用例失败。重新配置构建资源后[小范围复测](../../build_qa/guide-conflicts/verified/reduced.xml)通过 19 项。

最终 [界面与配置](../../build_qa/guide-conflicts/verified/final.xml) 55 项、[属性编辑](../../build_qa/guide-conflicts/verified/properties.xml) 11 项、[FGD 单元测试](../../build_qa/guide-conflicts/verified/unit.xml) 8 项全部通过，按测试名去重共 74 项。涵盖旧配置迁移、切换游戏、语言、枚举存储、开关高位、空值、未改动坐标及外部冲突。保留[构建日志](../../build_qa/guide-conflicts/verified/build.log)、[开关截图](../../build_qa/guide-conflicts/verified/door-flags.png)和[当前测试版](../../build_qa/guide-conflicts/verified/gams.exe)。

从仓库根目录打开 MSVC 2022 x64 开发者 PowerShell，使用已有本地依赖。复现时可另选新的 build_qa 子目录以保留证据。

```powershell
$env:VSLANG="1033"
$qa="$PWD/build_qa/guide-conflicts/verified"
New-Item -ItemType Directory -Force -Path $qa | Out-Null
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$PWD/.deps -DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2 -DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams gams_tests -j 10
$env:GAMS_GUIDE_CAPTURE=$qa
$env:GAMS_GUIDE_AUDIT="$qa/final.json"
& "$qa/gams_ui_tests.exe" "--gtest_filter=EntityGuide.*:Desktop.Bundled*:Desktop.Retired*:Desktop.ClearedOrLegacy*:Desktop.DetectedSteamModel*:Desktop.MissingFgd*:Desktop.SwitchProfile*:Desktop.InvalidCompilerFgd*:StudioDesktop.*:BeginnerGuide.*:Desktop.ChineseFgd*:EditorLayoutTest.Language*:EditorLayoutTest.ChineseFgd*:EditorLayoutTest.SparseLight*:AssistantQuestions.M23BrowseEveryGuide*:AssistantQuestions.LocalizedExamples*:AssistantQuestions.SwitchingMapClearsQuestions*:AssistantEvidence.BundledManual*" "--gtest_output=xml:$qa/final.xml" *> "$qa/final.log"
& "$qa/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.RetiredToolSettings*:EditorLayoutTest.FgdProperties*:EditorLayoutTest.ObjectPropert*:EditorLayoutTest.UnnamedSpawnFlags*:EditorLayoutTest.OpeningPlayerProperties*:EditorLayoutTest.EntityFacing*:EditorLayoutTest.SelectedFgdDoor*" "--gtest_output=xml:$qa/properties.xml" *> "$qa/properties.log"
& "$qa/gams_tests.exe" "--gtest_filter=Fgd.*" "--gtest_output=xml:$qa/unit.xml" *> "$qa/unit.log"
```

未使用真实地图、游戏、HLDS 或真实编译流程。未验证 x86、全量回归和性能，未打包或发布。

## 清理后复核

保留报告后，逐文件检查[清单](../../build_qa/guide-conflicts/cleanup.csv)中的路径、占用状态和长度。已删除 929 个本轮产生的中间文件、旧测试程序副本、重复依赖、缓存和多余截图。按删除前长度和删除后不存在的路径合计 1,198,976,777 字节（1,143.43 MiB）。保留可运行测试版、测试程序、所需依赖和各轮证据。

清理后再次运行界面测试，过滤器为 `EntityGuide.*:Desktop.Bundled*:Desktop.Retired*:Desktop.ClearedOrLegacy*`，以及单元测试 `Fgd.*`。[界面 20 项](../../build_qa/guide-conflicts/verified/postcleanup.xml)和[解析 8 项](../../build_qa/guide-conflicts/verified/postunit.xml)均通过。[再次导出的属性清单](../../build_qa/guide-conflicts/verified/postcleanup.json)与清理前逐项相同，重复测试不另计入 74 项。
