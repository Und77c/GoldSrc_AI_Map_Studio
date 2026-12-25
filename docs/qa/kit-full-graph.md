# 实体仓库默认显示完整关联图 · 2026-12-22

## 看完整组合

选择「KZ 计时器 · 整套」，仓库自动将 245 个实体放进同一个画布。输入与触发 3 个，控制逻辑 200 个，显示与执行 42 个。颜色同「模块总览」。缩略图在空间足够时显示编号，鼠标悬停可看实体名称。原来的「模块总览」仍可单独打开。

![完整计时器](kit-full-graph-overview.png)

滚轮朝鼠标位置缩放。用左右箭头或 Shift+滚轮横移，按住中键拖动可查看上下左右。点「适应窗口」回到完整视图。要单独看当前实体的上下游，点「聚焦当前实体」。

![放大后查看卡片和连线](kit-full-graph-zoom.png)

## 实测

Windows x64，基于 3c8c9b9 及工作区已有改动。MSVC 2022 19.44，C++20，Qt 6.8.1 Widgets，Ninja Release，GoogleTest 1.15.2。使用合成 MAP、内置组合及临时仓库。两种缩放分别运行同一组专项。

| Qt 界面缩放 | 最终通过 | GoogleTest 用时 | 首次画布比例 | 本机验证记录 |
| --- | --- | --- | --- | --- |
| 100% | 13/13 | 5.159 秒 | 16% | [日志](../../build_qa/kit-full-graph/tests.log) · [XML](../../build_qa/kit-full-graph/tests.xml) |
| 150% | 13/13 | 5.488 秒 | 13% | [日志](../../build_qa/kit-full-graph/scale150/tests.log) · [XML](../../build_qa/kit-full-graph/scale150/tests.xml) · [全图](../../build_qa/kit-full-graph/scale150/kit-whole.png) · [放大](../../build_qa/kit-full-graph/scale150/kit-enlarged.png) |

- 打开仓库、放大平移后点「适应窗口」、切到加血板再回到计时器，三次在画布内框选均选中 245 个实体。加血板的触发区和门同时可见。
- 左右箭头、Shift+滚轮和横向滚动事件移动卡片的屏幕位置，缩放比例保持不变。手动缩放后改变窗口大小不会重置比例。查看后返回的计时器内容与原组合逐字节相同。
- 还验证了手动切到模块、从 3D 预览定位、全图双击编辑、撤销、切换聚焦、框选、保存与恢复排版。检查英、日、韩、俄四种语言的三个新增资源键。

## 调整过程与本机记录

[第一次专项](../../build_qa/kit-full-graph/first.xml)通过 12/13。初次布局时使用了尚未稳定的尺寸，[首次只显示 7%](../../build_qa/kit-full-graph/first-viewport.png)，点「适应窗口」后为 12%。改为在画布实际尺寸变化时重新取景，并把同一层的长列分到相邻列。[单项复测](../../build_qa/kit-full-graph/refit-test.xml)通过。随后 [100%](../../build_qa/kit-full-graph/before-adaptive.xml) 和 [150%](../../build_qa/kit-full-graph/scale150/before-adaptive.xml) 均通过 13 项。[150% 的初版全图](../../build_qa/kit-full-graph/scale150/before-adaptive.png)只用到 9% 的画布缩放，编号空间不足。按画布宽高计算列容量后再次验证，最终结果见上表。

## 复现

从 VS 2022 x64 开发者 PowerShell 在项目根目录运行，使用新的 QA 目录。

```powershell
$b='build_qa/kit-full-graph-repeat'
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
    & "$b/gams_ui_tests.exe" '--gtest_filter=EntityLibraryGraph.*:EntityGraphSaveLibrary.*:EntityGraphLayout.*:EntityGraphSelect.OverviewSelectsMiniaturesAndSkipsWorld' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

保留[配置](../../build_qa/kit-full-graph/config.log)、[构建](../../build_qa/kit-full-graph/build.log)、[取景修正](../../build_qa/kit-full-graph/refit.log)、[导航验证构建](../../build_qa/kit-full-graph/verify.log)、[最终构建](../../build_qa/kit-full-graph/adaptive.log)和[测试版（已清理）](refine-1224.md#archive-kit-full-graph)。测试版 SHA-256 为 `1ED0EA429D47B96105AC07CE0B72AE4F8E1267A4E32C2732F3CB0F80CE789E13`。

## 未验证项和限制

图中显示能解析的组内静态连线。密集区域仍可能有交叉，查看细节可放大或聚焦。未逐条人工核对连线，未用实体触控板验证。Qt 部署工具提示缺少 .deps/translations/catalogs.json，未逐语言验证界面。未使用真实地图、启动游戏或 HLDS，未跑完整回归或打包。用时为实测，未估算性能收益。

## 清理

按[清单](../../build_qa/kit-full-graph/cleanup.csv)核对本轮独立 QA 目录内的中间文件、临时缓存和重复截图。保留当前测试版及运行依赖、报告、复现记录与引用的图片。

共删除 493 个文件，按清理前文件长度实测合计 609,987,366 字节（581.73 MiB）。首批删除 482 项，编译器退出后再清理 11 个临时 DLL。第二批合计实测 2,242,352 字节。重试时清单误记了这 11 项的单项大小，已按上轮相同编译器缓存的文件名补录并标记来源，总量与删除前一致。核对后无残留，测试版哈希不变，报告链接均可读取。
