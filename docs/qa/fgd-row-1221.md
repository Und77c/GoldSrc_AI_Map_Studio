# 对象属性下拉框与参数来源 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-fgd-row-1221) · [文件摘要](../../build_qa/fgd-row-1221/hash.log) · [类列表](../../build_qa/fgd-row-1221/images/group-list.png) · [分组属性](../../build_qa/fgd-row-1221/images/group-field.png) · [自定义键](../../build_qa/fgd-row-1221/images/group-custom.png) · [跨文件继承](../../build_qa/fgd-row-1221/images/field-source.png)

## 条件与复现步骤

基线为 56a1d5b 和工作区已有改动。Windows x64、MSVC 19.44、Qt 6 Widgets、Ninja Release、GoogleTest。使用已有 FGD、合成 FGD 和房间固定样例。临时 MAP 只截取固定样例中的一个笔刷，构造 `func_group`，加入 `_tb_type`、`_tb_name`、`_tb_id` 和 `_tb_layer_sort_index`。

在项目根目录执行，使用新的独立测试目录。保留现有环境依赖。

```powershell
$b='build_qa/fgd-row-repeat'
New-Item -ItemType Directory "$b/tmp","$b/images" -ErrorAction Stop | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:QT_SCALE_FACTOR='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests gams_tests
& "$b/gams_tests.exe" '--gtest_filter=Fgd.FieldSourceSurvivesSameNamedBaseAndCaptionTranslation:Fgd.RelativeIncludeCycleAndMalformedInput:Fgd.SharedBaseAndEntityNameResolvesInEitherDeclarationOrder'
$env:GAMS_LAYOUT_SCREENSHOTS="$pwd/$b/images"
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap:EditorLayoutTest.FuncGroupShowsSourceForSelectedPropertyAndCustomKeys:EditorLayoutTest.ChineseLightDisplaysTranslatedFieldsAndKeepsMapValues:EditorLayoutTest.SlidingDoorChoicesShowZeroDefaultsAndPreserveLegacyValues:EntityGuide.FgdSourceTracksIncludesCompanionsAndReloadWithoutChangingClassNames'
$env:QT_SCALE_FACTOR='2'
New-Item -ItemType Directory "$b/images/zoom" -Force | Out-Null
$env:GAMS_LAYOUT_SCREENSHOTS="$pwd/$b/images/zoom"
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap:EditorLayoutTest.FuncGroupShowsSourceForSelectedPropertyAndCustomKeys'
```

## 实测

- [核心 3 项](../../build_qa/fgd-row-1221/unit.log)核对同名基类、相对包含、继承、翻译标题、内存文本。类名同为 Light 时仍取声明字段的文件。
- [首次界面检查](../../build_qa/fgd-row-1221/ui.log)中，快速绑定接口拒绝 `func_group`，改用直接打开合成 MAP 模拟已有分组。没有改变可快速绑定的实体名单。[第二次界面检查](../../build_qa/fgd-row-1221/checked-ui.log)发现滚动条的可见状态需要等窗口布局完成，测试改为等到可见并实际滚动到列表底部。
- [最终界面 5 项通过](../../build_qa/fgd-row-1221/final-ui.log)。类列表超过 48 项时，弹窗仍不超过 10 行，有可见滚动条并可滚动。下拉行没有来源提示。点击字段名和对应值、打开选项框、切换智能显示、切换实体类、点击未定义键均按当前行更新。点击确定和取消均未改变测试草稿的修订号。固定样例的中文标签、门选项与其他入口的来源列继续通过对应检查。
- [两倍缩放 2 项复测通过](../../build_qa/fgd-row-1221/zoom.log)。[类名列表](../../build_qa/fgd-row-1221/images/zoom/group-list.png)和[选中分组属性](../../build_qa/fgd-row-1221/images/zoom/group-field.png)均能看到完整控件。可用高度较小时属性表自身可滚动。
- 使用 `zhlt.zh-CN.fgd` 直接作为定义文件时，「可穿过」显示该文件。若仅以中文文件提供翻译，来源仍为实际声明参数的文件。自定义键没有声明时不沿用上一行文件名。
- [配置](../../build_qa/fgd-row-1221/config.log) · [初始构建](../../build_qa/fgd-row-1221/build.log) · [重新编译](../../build_qa/fgd-row-1221/rebuild.log) · [布局调整](../../build_qa/fgd-row-1221/layout-build.log) · [最终构建](../../build_qa/fgd-row-1221/final-build.log)。字段结构改动后重编早期生成的对象和相关调用方。[对象清单](../../build_qa/fgd-row-1221/recompile.csv)

## 未验证项

范围限于对象属性和对应 FGD 声明路径。未使用真实地图、启动游戏或 HLDS、运行全量回归或打包发布。未验证 x86、所有第三方 FGD 或所有语言的视觉效果，未做性能估算。

## 清理核验

按[本轮清单](../../build_qa/fgd-row-1221/cleanup.csv)清理并核实 492 个中间文件、测试程序及缓存，按已删除文件长度合计 647,721,442 字节（617.7 MiB）。保留测试版、运行依赖、报告、截图与日志。未测文件系统分配块变化。
