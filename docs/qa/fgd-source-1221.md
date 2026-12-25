# 实体类型显示 FGD 来源 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-fgd-source-1221) · [下拉列表](../../build_qa/fgd-source-1221/field-list.png) · [选中后](../../build_qa/fgd-source-1221/field-selected.png) · [200% 列表](../../build_qa/fgd-source-1221/zoom-list.png) · [200% 选中后](../../build_qa/fgd-source-1221/zoom-selected.png)

## 实测

Windows x64，MSVC 2022、C++20、Qt 6 Widgets、GoogleTest 1.15.2，Release。基线为 56a1d5b 与[已有 86 个修改及 70 个未跟踪项](../../build_qa/fgd-source-1221/baseline.txt)。保留已有修改，本次未更改二维旋转快捷键。

[修改前](../../build_qa/fgd-source-1221/before.log)使用合成文件导入点实体和固体实体，列表里取不到定义来源，也没有当前类型的来源标签。[首轮 6 项测试](../../build_qa/fgd-source-1221/source.log)通过，增加选区来源、同名文件区分、默认类型和资源放置检查后，[最终 10 项测试](../../build_qa/fgd-source-1221/labels.log)全部通过。

| 场景 | 结果 |
| --- | --- |
| `game.fgd` 包含 `lights.fgd`，再加载 `extra.fgd` | `func_door` 标记为 game.fgd，`light` 标记为 lights.fgd，`info_target` 标记为 extra.fgd |
| 配套文件也声明 light | 保留第一份定义和说明。只加载 extra.fgd 后标记同步改变，全部清空后旧标记消失 |
| 不同目录下的 shared.fgd | 显示 one/shared.fgd 和 two/shared.fgd。来源行提示保留完整路径 |
| 类型、选区和对象属性 | 原始类名保持不变。中文灯光类仍有原说明，显示 counter-strike.zh-CN.fgd，确认后未改动 MAP 字节。合成实体的选区显示 objects.fgd |
| 配置、模板和资源放置 | 应用配置后默认点实体显示 layout.fgd。模板、WAV、WAD、精灵放置和撤销相关的指定用例通过 |
| 实体指南 | 可通过 lights.fgd 找到 light，概述包含实际声明路径 |
| [200% 缩放](../../build_qa/fgd-source-1221/scale.log) | 2 项重复两轮，4/4 通过。检查了两种缩放下的列表和当前项截图 |
| [Vulkan 专项](../../build_qa/fgd-source-1221/preview.log) | 1/1 通过。保留旧 OpenGL 选项时，MAP、漫游和 BSP 仍使用 Vulkan。[测试目录](../../build_qa/fgd-source-1221/modules.log)未发现文件名含 OpenGL 的模块 |

[实现](../../apps/desktop/fgd_class_field.cpp)使用合并后类定义中的 sourceFile。文件名只参与显示，未拼进类名或模板值。配置页的默认类型取自当前已载入的列表，点「应用」后刷新。当前定义没有来源文件时不标注。重名文件显示一级父目录，如果父目录也同名，可悬停核对完整路径。

## 范围

只测试合成数据、固定样例与内置 FGD。未使用用户真实地图，未启动游戏或 HLDS。未对每种第三方 FGD 和语言逐一验证，未单独操作右键绑定菜单。未做性能估算、全量回归、正式打包或发布。

## 复现

[来源测试](../../tests/integration/entity_guide.cpp) · [属性测试](../../tests/integration/editor_layout.cpp) · [配置测试](../../tests/integration/desktop.cpp) · [配置日志](../../build_qa/fgd-source-1221/config.log) · [初始构建](../../build_qa/fgd-source-1221/build.log) · [重新构建](../../build_qa/fgd-source-1221/labels-build.log)

在项目根目录使用独立空 QA 目录和已有本地依赖。重跑可另设目录以保留本轮结果。

```powershell
$b='build_qa/fgd-source-1221'
New-Item -ItemType Directory -Force "$b/tmp"
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_FGD_SOURCE_SHOT="$pwd/$b/field"
& "$b/gams_ui_tests.exe" '--gtest_filter=EntityGuide.FgdSource*:EditorLayoutTest.ChineseLightDisplaysTranslatedFieldsAndKeepsMapValues:EditorLayoutTest.FgdPropertiesFollowClassAndCommitOnlyEditedValues:EditorLayoutTest.ToolRailSwitchesObjectAndTextureControls:EntityGuide.CustomClassesUseOwnFieldsAndKind:Desktop.ChineseFgdEditionAppliesCancelsAndSurvivesRestart:Desktop.ConfigurationPagesAndApplyCancel:StudioDesktop.FgdVirtualDefaultsTemplateCaptureAndReplacementCancellation:AssetBrowser.OpenIndexedEntriesPlaceAndUndo:AssetBrowser.PlacesWavAndAttachesWadFromAnAddedDirectory'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
$env:QT_SCALE_FACTOR='2'
$env:GAMS_FGD_SOURCE_SHOT="$pwd/$b/zoom"
& "$b/gams_ui_tests.exe" '--gtest_filter=EntityGuide.FgdSource*:EditorLayoutTest.ChineseLightDisplaysTranslatedFieldsAndKeepsMapValues' --gtest_repeat=2
```

## 清理

按[本轮文件清单](../../build_qa/fgd-source-1221/rebuildable.csv)核对位置、链接、大小和修改时间。保留测试版、运行依赖、截图、日志与复现用例。

清理 457 个编译中间文件、测试程序及缓存，按实际文件长度合计 596,723,496 字节（569.08 MiB），清单残留 0。清理前后测试版 SHA-256 均为 E295E75DBEF10D140678C99756AC255B76F627D9736C510830C4576A2FF122EE。已核对[最终状态](../../build_qa/fgd-source-1221/final-status.txt)，无暂存改动，`git diff --check` 通过。
