# MAP 实体关联图专项验证 · 2026-12-22

从「地图 → 实体关联图…」打开。示例中，左边两个实体都指向中间的 `sequence`。它在 0.5 秒这个输出上引用了两盏同名灯。右下角红色虚线表示草稿里没有匹配 `missing` 的实体。点卡片可逐步查看相邻引用，图中时间取自字段，未在游戏中测量。

![合成地图的关联图](entity-graph.png)

## 实测

在提交 `3ba57c9` 的工作区保留既有 AGENTS.md 修改。Windows x64、MSVC 2022 19.44、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。仅使用项目合成房间、内存中新增的实体和临时合成 FGD。[测试程序（已清理）](refine-1224.md#archive-entity-graph) 的 SHA256 为 `FBDFCB78948F4879A87B0FD3EF5CE024B3C9F98795517DB6DC9191C0957C6791`。

- 100% 缩放下三项全部通过，耗时 1.762 秒。[日志](../../build_qa/entity-graph/tests.log)和 [XML](../../build_qa/entity-graph/tests.xml)。
- 150% 缩放下相同三项全部通过，耗时 1.899 秒。[日志](../../build_qa/entity-graph/scale150/tests.log)、[XML](../../build_qa/entity-graph/scale150/tests.xml)和[截图](../../build_qa/entity-graph/scale150/entity-graph.png)。查看两张中文截图，示例中的节点、箭头和文字均可辨认。
- `EntityGraphFollowsTimedOutputsAndLocatesWithoutEdits` 覆盖选区、入向和出向引用、循环、带 # 后缀的定时输出、缺失目标、同名定位、历史返回和草稿字节及修订号不变。
- `EntityGraphSearchPagingAndSpecialReferences` 覆盖孤立实体、大小写搜索、编号、无结果、翻页、自引用、条件和动态移除目标，关闭保留原选区。
- `EntityGraphReadsFgdAndRejectsStaleLocation` 用自定义字段核对 FGD 引用，模拟草稿变化后按定位，确认不会跳到快照中的实体。
- 脚本核对英文、俄文、日文和韩文 JSON 中本功能使用的 20 个界面键，每种语言每键有一条非空译文，占位符一致。Qt 部署工具提示本机缺少 translations/catalogs.json，应用自身的翻译用内嵌 JSON。未逐语言目测。
- [配置](../../build_qa/entity-graph/config.log)后，第一次并行构建早于新函数写完，[链接未找到函数](../../build_qa/entity-graph/build.log)。写完后[重新链接成功](../../build_qa/entity-graph/incremental.log)。[调整搜索](../../build_qa/entity-graph/build2.log)后继续改进坐标显示，最终以[本次构建](../../build_qa/entity-graph/checked.log)为准。

## 复现

在 VS 2022 x64 开发者 PowerShell 中从项目根目录运行。以下示例使用新的 QA 目录。

```powershell
$b='build_qa/entity-graph-repeat'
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
    & "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.EntityGraph*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 范围

没有估算性能收益。未测试真实地图、极大地图、游戏运行时触发行为或完整回归。未修改渲染器、打开游戏或 HLDS、打包或发布。

## 清理

按[清单](../../build_qa/entity-graph/cleanup.csv)逐文件核验路径、占用和文件长度，删除 459 个本轮产生的编译中间文件和临时缓存，按文件长度合计 584,637,685 字节（557.55 MiB），复查残留 0 项。保留测试版和运行依赖、测试程序、报告和证据。编译服务仍在运行，暂留 `build_qa/entity-graph/tmp/VBCSCompiler` 下 11 个缓存文件，共 2,242,352 字节。最终检查 Git 状态及差异，未暂存，`git diff --check` 通过。
