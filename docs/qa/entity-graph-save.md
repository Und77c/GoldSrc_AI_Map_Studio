# 从实体关联图保存组合 · 2026-12-22

## 实测

Windows x64，在 3c8c9b9 和工作区已有改动上构建。使用 MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。数据为合成 MAP 和临时组合库。只运行关联图、实体仓库及相关文件读写专项。

| Qt 缩放 | 通过 | 失败 | GoogleTest 用时 | 本机记录 |
| --- | --- | --- | --- | --- |
| 100% | 48/48 | 0 | 15.109 秒 | [日志](../../build_qa/entity-graph-save/tests.log) · [XML](../../build_qa/entity-graph-save/tests.xml) |
| 150% | 48/48 | 0 | 15.918 秒 | [日志](../../build_qa/entity-graph-save/scale150/tests.log) · [XML](../../build_qa/entity-graph-save/scale150/tests.xml) |

同一组用例分别运行两次。此前相关用例 [44/44](../../build_qa/entity-graph-save/first.xml)，首批新增用例 [3/3](../../build_qa/entity-graph-save/initial.xml)。最终的 48 项已包含这两组及仓库界面往返测试。

- **框选和取消**　在地图窗口框选 2 个实体，右键和 Ctrl+Shift+S 都能打开保存窗口。加入直接关联后共 3 个，整条关联链共 4 个。上下游均能加入，环路不重复计数，无关实体和缺失目标不加入。取消后地图内容不变。
- **跨图复用**　选取编号不连续的控制器和双固体门，重新读取后保留两块固体、0.5 和 2.5 秒的延迟及组外目标。目标草稿已有 kz_gate 和指向 kz_2_gate 的悬空引用，放置后使用 kz_3_gate。坐标从 (8, 8, 8) 平移到 (40, 24, 8)。布局按新编号合并，原卡片位置不变。撤销后 MAP 内容恢复。
- **写入保护**　重名、非法名称及保存前草稿变动均未覆盖原组合。无布局的旧组合能读取，损坏的布局和成员数不匹配的布局被忽略。
- **仓库往返**　在仓库的关联图上将门卡片上移 42 像素，框选触发区，加入直接相连的门。保存后「补给站」立即出现在「我的组合」中。重新打开可读到用途说明和移动后的布局。放置用的 MAP 数据无布局标记。

## 保存流程

默认只保存框选的实体。清单中灰色的成员没有加入。

![框选范围和未包含的邻居](entity-graph-save-scope.png)

加入直接关联的实体后，核对名称、用途、实体和固体数量。

![保存组合的清单和预览](entity-graph-save-preview.png)

从「我的组合」重新打开，查看门卡片的位置。

![再次打开组合](entity-graph-save-restored.png)

本机 150% 截图包括[选区](../../build_qa/entity-graph-save/scale150/save-scope.png)、[保存预览](../../build_qa/entity-graph-save/scale150/kit-save.png)和[重新打开](../../build_qa/entity-graph-save/scale150/kit-restored.png)。

## 复现

在 VS 2022 x64 开发者 PowerShell 中从项目根目录运行，使用独立目录。

```powershell
$b='build_qa/entity-graph-save-repeat'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EntityGraphSave*.*:ShapeLibrary.ReopenedLibraryRetainsOnlySelectedBrushesAndOwnerFields:EntityLibrary*.*:EditorLayoutTest.EntityGraph*:EntityGraphCreate*.*:EntityGraphDelete*.*:EntityGraphCopy*.*:EntityGraphLayout*.*:EntityGraphSelect*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

本机保留[配置记录](../../build_qa/entity-graph-save/config.log)、[初次构建](../../build_qa/entity-graph-save/build.log)、[增量构建](../../build_qa/entity-graph-save/check.log)、[新增用例构建](../../build_qa/entity-graph-save/save.log)、[最后构建](../../build_qa/entity-graph-save/verify.log)及[测试版（已清理）](refine-1224.md#archive-entity-graph-save)。测试版 SHA-256 为 `3C0B1B667F180EFEC95F4C0221F2A2A5E53605FF21C145CC600DA3C62C8A93F9`。

## 限制与未验证项

保存范围只追踪可解析的静态连线。未包含的目标保留原名，跨图放置时需核对组外连线。Qt 部署工具提示缺少 .deps/translations/catalogs.json。已检查英文、日文、韩文和俄文资源键及占位符，未逐语言验收界面。未使用真实地图，未启动游戏或 HLDS，未运行完整回归，未打包发布。用时仅为测试实测值，未估算性能收益。

## 清理

按[本轮清单](../../build_qa/entity-graph-save/cleanup.csv)核对目录、路径和文件大小。仅清理该独立 QA 目录内本轮生成的编译中间文件、缓存和重复截图。保留运行依赖、测试版、日志、截图和 XML。

实测删除 522 个文件，按文件长度合计释放 610,087,545 字节（581.82 MiB）。清单内残留 0 项。清理后测试版 SHA-256 与清理前一致。
