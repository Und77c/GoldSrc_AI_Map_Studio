# 实体关联图单击高亮 · 2026-12-22

## 操作

单击卡片高亮当前实体及全部直接上下游。蓝线表示触发来源，橙线表示它指向的目标。双向关联的卡片显示粉色。高亮不会改变复制、保存和删除的选区。在画布上按 Esc 可清除高亮，单击空白处会同时清空选择。

![直接关联的实体和线条](graph-highlight-direct.png)

在全图勾选「整条关联链」后，沿两个方向继续查找，紫色显示间接关联。图中的 #8 也能触发两盏灯，但与 #4 没有直接连线。

![整条关联链](graph-highlight-chain.png)

仓库中单击缩略卡片保留当前视野，双击缩略卡片可放大定位。完整卡片仍可双击编辑。这里选择内置计时器的开始按钮，显示 4 个直接下游。

![仓库中的开始按钮](graph-highlight-kit.png)

## 实测

Windows x64，基于 3c8c9b9 和工作区已有改动。使用 MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。输入为合成房间、临时仓库及内置计时器。只运行相关专项。

| 界面缩放 | 最终通过 | GoogleTest 用时 | 本机记录 |
| --- | --- | --- | --- |
| 100% | 29/29 | 12.482 秒 | [日志](../../build_qa/graph-highlight/tests.log) · [XML](../../build_qa/graph-highlight/tests.xml) |
| 150% | 29/29 | 13.418 秒 | [日志](../../build_qa/graph-highlight/scale150/tests.log) · [XML](../../build_qa/graph-highlight/scale150/tests.xml) |

- 从聚焦模式进入全图。含重复延迟输出、两个同名目标、双向环路和无关成员的合成图验证了当前实体、直接上下游、双向与间接关系。去掉卡片和图例区域后，检查实际绘制的蓝线、橙线以及切换前后的紫线像素。切换实体、空白清除和 Esc 均不修改 MAP 或草稿修订号。
- 17 个发送方与 17 个同名接收方共用汇合点。点击发送方应高亮全部接收方，反向点击验证全部发送方。其他同侧实体没有被误标，Ctrl 多选可独立保留或取消。
- 仓库 245 个实体的缩略图单击后保持缩放，检查当前卡片像素、双击放大到 100% 和「适应窗口」后清除高亮的画面。验证编辑、连线、布局、框选与保存组合的相关用例。四种非中文资源均包含新增的 6 个键。

本机 150% 截图包括[直接关联](../../build_qa/graph-highlight/scale150/trace-direct.png)、[整条关联链](../../build_qa/graph-highlight/scale150/trace-chain.png)和[仓库](../../build_qa/graph-highlight/scale150/kit-trace.png)。

## 调整记录

[初次构建](../../build_qa/graph-highlight/build.log)在回调尚未完成时报告 pick 未声明，补齐后[增量构建](../../build_qa/graph-highlight/check.log)通过。[初测](../../build_qa/graph-highlight/initial.xml)通过两项。[首次 29 项](../../build_qa/graph-highlight/first.xml)中有一项在准备样例时失败，批量创建接口一次最多接受 8 个点实体。改为分 17 批创建，每批一对，仍保留全部 289 个发送与接收配对，复测结果见上表。

## 复现

在 VS 2022 x64 开发者 PowerShell 中从项目根目录运行，使用新 QA 目录。

```powershell
$b='build_qa/graph-highlight-repeat'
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
    & "$b/gams_ui_tests.exe" '--gtest_filter=EntityGraphHighlight.*:EntityLibraryGraph.*:EntityGraphLayout.*:EntityGraphSelect.*:EditorLayoutTest.EntityGraph*:EntityGraphSave*.*' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

本机保留[配置记录](../../build_qa/graph-highlight/config.log)、[专项构建](../../build_qa/graph-highlight/verify.log)、[样例修正后构建](../../build_qa/graph-highlight/rebuild.log)和[测试版（已清理）](refine-1224.md#archive-graph-highlight)。测试版 SHA-256 为 `1FFF1A333C72D14469AAD3E60A34AF8702920363D76542B358034A84F8E3F1EE`。

## 限制与未验证项

高亮按图中可解析的静态引用计算，动态名称、缺失目标、仓库外的实体不参与追踪。聚焦模式保留分页，查看全部分支可点「显示全部」。部署工具提示缺少 .deps/translations/catalogs.json，未逐语言验收界面。没有测试真实地图、启动游戏或 HLDS，没有运行完整回归或打包。用时为实测，未估算性能收益。

## 清理

按[本轮清单](../../build_qa/graph-highlight/cleanup.csv)核对项目内独立 QA 目录、文件大小与占用状态。保留报告、截图、日志、测试版及依赖。

编译器正常退出后清理最后 11 个临时 DLL。本轮共清理 514 个中间文件、重复截图和缓存，按文件长度实测释放 612,848,802 字节（584.46 MiB）。清单内残留 0 项，测试版 SHA-256 未变化。报告和 19 个本机链接均可读取。
