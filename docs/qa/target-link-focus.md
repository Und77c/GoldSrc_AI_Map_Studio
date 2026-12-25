# 点击固体与实体目标连线 · 2026-12-22

## 现象和操作

「显示实体目标连线」开启时，旧逻辑只在选中编号为负时显示总览。点墙后选中的是 worldspawn，查不到它的连线，结果变成空列表。世界固体批量更新时还会跳过连线重建。这两条路径均已调整。没有有效连接时恢复全图绿线，已有选区不变。

1. 点普通世界固体。图中间是选中的墙，绿线被墙遮住的部分仍按深度隐藏，左右两段都保留。可在[顶视图](target-link-focus-world-topView.png)查看整条线。

![普通固体保留总览](target-link-focus-world-cameraView.png)

2. 把同一个固体改为按钮。没有连接时仍显示总览。连上后，右侧的 end 触发按钮，按钮触发左侧的 source。看箭头方向和文字颜色即可区分。

![蓝色输入和金色输出](target-link-focus-button-cameraView.png)

3. 让左侧实体反过来也触发按钮。两条反向线合并为一条绿色双向线。对单个固体构成的门或按钮，箭头按包围盒边界留出空间。多个固体组成的实体仍以中心为锚点，包围盒相交且没有可用线段时也保留中心连线。

![互相触发](target-link-focus-mutual-cameraView.png)

[双向连线顶视图](target-link-focus-mutual-topView.png) · [150% 近景](../../build_qa/target-link-focus/final150/mutual-cameraView.png)

参考 [bspguy 的选区遍历、配色与双向关系处理](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/src/editor/Editor_draw.cpp#L1551-L1660)。本项目保留金色输出和蓝色输入，增加绿色双箭头。空选区及无关联对象保留全图总览是本项目的交互选择。使用现有 Qt 与 Vulkan 绘制路径，没有导入第三方代码。

## 实测

基于 3c8c9b9 的工作区，保留已有修改与未跟踪文件。Windows x64、MSVC 2022 19.44、C++20、Qt 6.8.1、Ninja Release、GoogleTest 1.15.2、NVIDIA GeForce RTX 5070。使用内存场景、项目固定样例和临时合成地图。测试版 [gams.exe（已清理）](refine-1224.md#archive-target-link-focus) 的 SHA256 为 `C274EF948AE5E8ED98A6DBFF689F2BB2F4511C482BF5426612CE5CE389A7D8DC`。

- [配置](../../build_qa/target-link-focus/config.log)、[构建](../../build_qa/target-link-focus/build.log)及[首次增量编译](../../build_qa/target-link-focus/updated.log)后，宽 32 单位的方块在 [100%](../../build_qa/target-link-focus/initial/tests.log) 和 [150%](../../build_qa/target-link-focus/scale150/tests.log) 缩放下均通过 14 项。
- 调整箭头位置和二维描边，扩大到宽 96 单位，[最终编译](../../build_qa/target-link-focus/arrows.log)后，100% 通过 14 项，用时 11.162 秒，见[日志](../../build_qa/target-link-focus/final100/tests.log)与 [XML](../../build_qa/target-link-focus/final100/tests.xml)。150% 通过相同 14 项，用时 10.786 秒，见[日志](../../build_qa/target-link-focus/final150/tests.log)与 [XML](../../build_qa/target-link-focus/final150/tests.xml)。
- 模拟鼠标点击 3D 视图中央的固体，检查所选实体、顶视和 3D 像素，覆盖普通墙体、开关、孤立点实体、无关联固体、按钮输入输出和双向关系。另测多选共享目标、反向去重、自引用、宽固体端点、重叠边界和 513×513 密集连接的选中优先显示。
- 检查四视图、线框深度、墙体遮挡、反向箭头两端像素、近处实体名和旧 OpenGL 设置。日志确认 3D 和 F5 走 Vulkan。四种翻译文件的工具提示键均唯一且非空。Qt 部署提示缺少 .deps/translations/catalogs.json，应用内翻译来自内嵌 JSON。

### 连线像素复核

读取最终 3D 截图的水平中央区域，从高度一半向上下各取 7 像素，逐像素统计精确 RGB 值。这个区域不含上方的彩色名称。总览绿为 #00FF00，金色为 #FFC436，蓝色为 #45D8FF，双向绿为 #4BFF7F。

| 当前选区 | 100% 缩放 | 150% 缩放 |
| --- | --- | --- |
| 普通墙体 | [总览绿 108](target-link-focus-world-cameraView.png) | [总览绿 130](target-link-focus-final150-world.png) |
| 无关联按钮 | [总览绿 108](target-link-focus-final100-unlinked-brush.png) | [总览绿 130](target-link-focus-final150-unlinked-brush.png) |
| 有输入和输出的按钮 | [金 205，蓝 205](target-link-focus-button-cameraView.png) | [金 236，蓝 236](target-link-focus-final150-button.png) |
| 与左侧实体互相触发 | [双向绿 248，蓝 205](target-link-focus-mutual-cameraView.png) | [双向绿 277，蓝 236](../../build_qa/target-link-focus/final150/mutual-cameraView.png) |

各行未列出的颜色均为 0 像素。墙体和无关联按钮保留同样数量的总览绿线，互相触发时金色单向箭头已经被绿色双向箭头替代。

## 复现

从 VS 2022 x64 开发者 PowerShell 进入项目根目录，使用新的 QA 目录。

```powershell
$b='build_qa/target-link-focus-repeat'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'

cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 5 --target gams gams_ui_tests -- -k 0
$filter='EditorLayoutTest.*TargetLink*:TargetLinkSelection.*:EditorLayoutTest.NearbyEntityNames*:VulkanPreview.*Link*:Hardware/BrushRendererTest.TargetLinks*:Hardware/BrushRendererTest.SelectedTargetArrow*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale$scale"
    $env:GAMS_LINK_SHOTS=$env:GAMS_LAYOUT_SCREENSHOTS
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$b/scale$scale/tests.xml"
}
```

## 范围与清理

目标连线仍按可见场景内能够解析且具有位置的实体生成，一次最多绘制 8,192 条。未验证真实地图、超大复杂固体的逐面贴合、手动拖动过程逐帧同步或性能变化，无性能估算。没有启动游戏、运行全量回归或打包发布。

保留报告、上图、日志、XML、测试程序及运行依赖。[清理清单](../../build_qa/target-link-focus/cleanup.csv)只覆盖本轮独立 QA 目录中的构建中间文件、可重建的缓存和未引用截图。

清理后逐项核对清单，560 个文件均已移除。目录文件合计从 720,589,354 字节降至 100,855,395 字节，实测释放 619,733,959 字节（约 591 MiB）。报告的 26 处本地引用均可读取。
